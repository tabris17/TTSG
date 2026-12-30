#include "evacountdown.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "resource.h"
#include "strings.h"
#include "util.h"

// The panel is drawn in the design coordinate space of the original eva-timer
// SVG (2133 x 1106) and scaled uniformly. The big popup is drawn flat ("front
// view") directly. When it shrinks to the top-right corner it is rendered into
// an off-screen bitmap and warped with a software homography that mirrors the
// SVG's CSS 3D transform ("perspective(58vw) translate(-16vw, 8vw)
// rotateX(-6deg) rotateZ(-18deg) rotateY(-36deg)"); the tilt ramps up while
// the window shrinks.

namespace {

constexpr double kDesignW = 2133.0;
constexpr double kDesignH = 1106.0;
// Margin (fraction of the window on each side) kept around the tilted mini view.
constexpr double kTiltPad = 0.03;
// CSS "viewport width" (in DIPs) used to size the tilted mini widget.
constexpr int kMiniElementDip = 300;

constexpr COLORREF kColorBlack = RGB(0, 0, 0);
constexpr COLORREF kColorOrange = RGB(0xF7, 0x93, 0x1E);
constexpr COLORREF kColorRed = RGB(0xFF, 0x00, 0x00);
constexpr COLORREF kColorLime = RGB(0x00, 0xFF, 0x00);
constexpr COLORREF kColorPurple = RGB(0x7F, 0x47, 0xDD);
// Color key for the area OUTSIDE the tilted panel rectangle (never drawn by
// the panel itself, so the black interior stays opaque).
constexpr COLORREF kColorKey = RGB(255, 0, 255);

// Horizontal gradient used by the EVA panel: red -> amber -> green, drawn over
// black (same stops as the SVG's linearGradient, slightly brighter than the
// SVG's 88% so it stays vivid on an opaque black window).
COLORREF GradientColor(double t)
{
    if (t < 0.0)
        t = 0.0;
    if (t > 1.0)
        t = 1.0;
    struct Stop {
        double p;
        double r, g, b;
    };
    static const Stop kStops[] = {
        {0.0, 0xC1, 0x27, 0x2D},
        {0.4, 0xFB, 0xAE, 0x17},
        {1.0, 0x00, 0x68, 0x37},
    };
    const Stop* a = &kStops[0];
    const Stop* b = &kStops[1];
    if (t > kStops[1].p) {
        a = &kStops[1];
        b = &kStops[2];
    }
    const double u = (t - a->p) / (b->p - a->p);
    const double r = a->r + (b->r - a->r) * u;
    const double g = a->g + (b->g - a->g) * u;
    const double bl = a->b + (b->b - a->b) * u;
    const double opacity = 0.94;
    return RGB((int)std::lround(r * opacity), (int)std::lround(g * opacity),
               (int)std::lround(bl * opacity));
}

// ---- small 2D/3D math helpers for the perspective warp ----

struct Mat4 {
    double m[4][4];
};

Mat4 Identity4()
{
    Mat4 r{};
    for (int i = 0; i < 4; ++i)
        r.m[i][i] = 1.0;
    return r;
}

Mat4 MatMul(const Mat4& a, const Mat4& b)
{
    Mat4 c{};
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j) {
            double s = 0.0;
            for (int k = 0; k < 4; ++k)
                s += a.m[i][k] * b.m[k][j];
            c.m[i][j] = s;
        }
    return c;
}

Mat4 RotX(double deg)
{
    const double r = deg * 3.14159265358979323846 / 180.0;
    const double c = std::cos(r), s = std::sin(r);
    Mat4 m = Identity4();
    m.m[1][1] = c;
    m.m[1][2] = -s;
    m.m[2][1] = s;
    m.m[2][2] = c;
    return m;
}

Mat4 RotY(double deg)
{
    const double r = deg * 3.14159265358979323846 / 180.0;
    const double c = std::cos(r), s = std::sin(r);
    Mat4 m = Identity4();
    m.m[0][0] = c;
    m.m[0][2] = s;
    m.m[2][0] = -s;
    m.m[2][2] = c;
    return m;
}

Mat4 RotZ(double deg)
{
    const double r = deg * 3.14159265358979323846 / 180.0;
    const double c = std::cos(r), s = std::sin(r);
    Mat4 m = Identity4();
    m.m[0][0] = c;
    m.m[0][1] = -s;
    m.m[1][0] = s;
    m.m[1][1] = c;
    return m;
}

struct PtD {
    double x, y;
};

// CSS transform matrix for the tilted view, using the window width as 100vw
// and the window height as the SVG element height (same aspect ratio).
Mat4 CssTiltMatrix(double W)
{
    const double d = 0.58 * W;
    Mat4 persp = Identity4();
    persp.m[3][2] = -1.0 / d;
    Mat4 trans = Identity4();
    trans.m[0][3] = -0.16 * W;
    trans.m[1][3] = 0.08 * W;
    Mat4 m = MatMul(persp, trans);
    m = MatMul(m, RotX(-6.0));
    m = MatMul(m, RotZ(-18.0));
    m = MatMul(m, RotY(-36.0));
    return m;
}

PtD ProjectDesign(const Mat4& cssM, double px, double py, double W, double H)
{
    const double cx = W * 0.5, cy = H * 0.5;
    const double x = px * (W / kDesignW) - cx;
    const double y = py * (H / kDesignH) - cy;
    const double X = cssM.m[0][0] * x + cssM.m[0][1] * y + cssM.m[0][3];
    const double Y = cssM.m[1][0] * x + cssM.m[1][1] * y + cssM.m[1][3];
    const double Wc = cssM.m[3][0] * x + cssM.m[3][1] * y + cssM.m[3][3];
    return {X / Wc + cx, Y / Wc + cy};
}

// Projected bounding box (in pixels) of the design rectangle under the CSS tilt
// for an element of width elemW (height derived from the SVG aspect ratio).
void TiltBounds(double elemW, double& outW, double& outH)
{
    static const double kC[4][2] = {
        {0.0, 0.0}, {kDesignW, 0.0}, {kDesignW, kDesignH}, {0.0, kDesignH}};
    const double elemH = elemW * kDesignH / kDesignW;
    const Mat4 M = CssTiltMatrix(elemW);
    double minX = 1e30, minY = 1e30, maxX = -1e30, maxY = -1e30;
    for (const auto& c : kC) {
        const PtD p = ProjectDesign(M, c[0], c[1], elemW, elemH);
        minX = (std::min)(minX, p.x);
        maxX = (std::max)(maxX, p.x);
        minY = (std::min)(minY, p.y);
        maxY = (std::max)(maxY, p.y);
    }
    outW = maxX - minX;
    outH = maxY - minY;
}

struct H3 {
    double m[3][3];
};

// Homography mapping the unit square (0,0),(1,0),(1,1),(0,1) to quad q[0..3].
H3 SquareToQuad(const PtD q[4])
{
    const double x0 = q[0].x, y0 = q[0].y;
    const double x1 = q[1].x, y1 = q[1].y;
    const double x2 = q[2].x, y2 = q[2].y;
    const double x3 = q[3].x, y3 = q[3].y;
    const double dx1 = x1 - x2, dx2 = x3 - x2, sx = x0 - x1 + x2 - x3;
    const double dy1 = y1 - y2, dy2 = y3 - y2, sy = y0 - y1 + y2 - y3;
    const double den = dx1 * dy2 - dy1 * dx2;
    double g = 0.0, h = 0.0;
    if (std::fabs(den) > 1e-12) {
        g = (sx * dy2 - sy * dx2) / den;
        h = (dx1 * sy - dy1 * sx) / den;
    }
    H3 H{};
    H.m[0][0] = x1 - x0 + g * x1;
    H.m[0][1] = x3 - x0 + h * x3;
    H.m[0][2] = x0;
    H.m[1][0] = y1 - y0 + g * y1;
    H.m[1][1] = y3 - y0 + h * y3;
    H.m[1][2] = y0;
    H.m[2][0] = g;
    H.m[2][1] = h;
    H.m[2][2] = 1.0;
    return H;
}

bool Invert3(const H3& a, H3& inv)
{
    const double m00 = a.m[0][0], m01 = a.m[0][1], m02 = a.m[0][2];
    const double m10 = a.m[1][0], m11 = a.m[1][1], m12 = a.m[1][2];
    const double m20 = a.m[2][0], m21 = a.m[2][1], m22 = a.m[2][2];
    const double c00 = m11 * m22 - m12 * m21;
    const double c01 = m12 * m20 - m10 * m22;
    const double c02 = m10 * m21 - m11 * m20;
    const double det = m00 * c00 + m01 * c01 + m02 * c02;
    if (std::fabs(det) < 1e-18)
        return false;
    const double id = 1.0 / det;
    inv.m[0][0] = c00 * id;
    inv.m[0][1] = (m02 * m21 - m01 * m22) * id;
    inv.m[0][2] = (m01 * m12 - m02 * m11) * id;
    inv.m[1][0] = c01 * id;
    inv.m[1][1] = (m00 * m22 - m02 * m20) * id;
    inv.m[1][2] = (m02 * m10 - m00 * m12) * id;
    inv.m[2][0] = c02 * id;
    inv.m[2][1] = (m01 * m20 - m00 * m21) * id;
    inv.m[2][2] = (m00 * m11 - m01 * m10) * id;
    return true;
}

// Bilinear sample of a top-down 32bpp DIB (pixels 0x00RRGGBB).
inline DWORD SampleBilinear(const DWORD* src, int sw, int sh, double fx, double fy)
{
    if (fx < 0.0)
        fx = 0.0;
    if (fy < 0.0)
        fy = 0.0;
    if (fx > sw - 1.0)
        fx = sw - 1.0;
    if (fy > sh - 1.0)
        fy = sh - 1.0;
    const int x0 = (int)fx, y0 = (int)fy;
    const int x1 = x0 + 1 < sw ? x0 + 1 : x0;
    const int y1 = y0 + 1 < sh ? y0 + 1 : y0;
    const double ndx = fx - x0, ndy = fy - y0;
    const int ax = (int)(ndx * 256.0), ay = (int)(ndy * 256.0);
    const int iax = 256 - ax, iay = 256 - ay;
    const DWORD p00 = src[(size_t)y0 * sw + x0];
    const DWORD p10 = src[(size_t)y0 * sw + x1];
    const DWORD p01 = src[(size_t)y1 * sw + x0];
    const DWORD p11 = src[(size_t)y1 * sw + x1];
    const int w00 = iax * iay, w10 = ax * iay, w01 = iax * ay, w11 = ax * ay;
    const int r =
        (((int)((p00 >> 16) & 255) * w00 + (int)((p10 >> 16) & 255) * w10 +
          (int)((p01 >> 16) & 255) * w01 + (int)((p11 >> 16) & 255) * w11) >>
         16);
    const int g =
        (((int)((p00 >> 8) & 255) * w00 + (int)((p10 >> 8) & 255) * w10 +
          (int)((p01 >> 8) & 255) * w01 + (int)((p11 >> 8) & 255) * w11) >>
         16);
    const int b =
        (((int)(p00 & 255) * w00 + (int)(p10 & 255) * w10 + (int)(p01 & 255) * w01 +
          (int)(p11 & 255) * w11) >>
         16);
    return ((DWORD)r << 16) | ((DWORD)g << 8) | (DWORD)b;
}

// Load the embedded digital.ttf (resource TTSG_DIGITAL_FONT). The buffer must
// stay alive for the process lifetime, hence the deliberate leak.
void LoadDigitalFont(HINSTANCE inst)
{
    HRSRC res = FindResourceW(inst, L"TTSG_DIGITAL_FONT", RT_RCDATA);
    if (!res)
        return;
    HGLOBAL global = LoadResource(inst, res);
    DWORD size = SizeofResource(inst, res);
    const void* data = global ? LockResource(global) : nullptr;
    if (!data || size == 0)
        return;
    void* copy = malloc(size);
    if (!copy)
        return;
    memcpy(copy, data, size);
    DWORD numFonts = 0;
    AddFontMemResourceEx(copy, size, nullptr, &numFonts);
}

RECT PrimaryWorkRect()
{
    RECT work{0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
    struct Context {
        RECT work;
        bool found;
    } ctx{work, false};
    EnumDisplayMonitors(
        nullptr, nullptr,
        [](HMONITOR m, HDC, LPRECT, LPARAM param) -> BOOL {
            MONITORINFO mi;
            mi.cbSize = sizeof(mi);
            if (GetMonitorInfoW(m, &mi) && (mi.dwFlags & MONITORINFOF_PRIMARY)) {
                auto* c = reinterpret_cast<Context*>(param);
                c->work = mi.rcWork;
                c->found = true;
                return FALSE;
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&ctx));
    return ctx.work;
}

// Bounds of the monitor the user was last working on; falls back to primary.
RECT MonitorRectFor(HWND hwnd)
{
    HMONITOR mon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (mon && GetMonitorInfoW(mon, &mi))
        return mi.rcMonitor;
    return RECT{0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
}

struct SegD {
    double x1, y1, x2, y2;
};

} // namespace

void EvaCountdownWindow::Init(HINSTANCE inst)
{
    inst_ = inst;
    LoadDigitalFont(inst);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    wc.lpszClassName = str::kEvaClass;
    classRegistered_ = RegisterClassExW(&wc) != 0;
}

void EvaCountdownWindow::ComputeBigRect(RECT& out) const
{
    const RECT mon = MonitorRectFor(GetForegroundWindow());
    const int monW = mon.right - mon.left;
    const int monH = mon.bottom - mon.top;
    // About half the screen in both directions, keeping the design aspect.
    int w = monW / 2;
    int h = (int)std::lround((double)w * kDesignH / kDesignW);
    const int maxH = monH / 2;
    if (h > maxH) {
        h = maxH;
        w = (int)std::lround((double)h * kDesignW / kDesignH);
    }
    out.left = mon.left + (monW - w) / 2;
    out.top = mon.top + (monH - h) / 2;
    out.right = out.left + w;
    out.bottom = out.top + h;
}

void EvaCountdownWindow::ComputeMiniRect(RECT& out) const
{
    const UINT dpi = GetUiDpi();
    const double elemW = (double)MulDiv(kMiniElementDip, dpi, 96);
    double boundsW = 0.0, boundsH = 0.0;
    TiltBounds(elemW, boundsW, boundsH);
    // The tilted view keeps kTiltPad of the window free on every side.
    const double fit = 1.0 - 2.0 * kTiltPad;
    const int w = (int)std::lround(boundsW / fit);
    const int h = (int)std::lround(boundsH / fit);
    const int gap = MulDiv(10, dpi, 96);
    const RECT work = PrimaryWorkRect();
    out.left = work.right - w - gap;
    out.top = work.top + gap;
    out.right = out.left + w;
    out.bottom = out.top + h;
}

void EvaCountdownWindow::Show(const FILETIME& deadlineFT)
{
    Hide();
    if (!inst_)
        return;
    deadlineFT_ = deadlineFT;

    RECT r;
    ComputeBigRect(r);
    // Layered from the start: the big front view is opaque (LWA_ALPHA 255),
    // then StartShrink() switches to a color key that only marks the area
    // outside the perspective-tilted rectangle as transparent.
    hwnd_ = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE |
                                WS_EX_LAYERED,
                            str::kEvaClass, L"", WS_POPUP, r.left, r.top, r.right - r.left,
                            r.bottom - r.top, nullptr, nullptr, inst_, this);
    if (!hwnd_)
        return;
    SetLayeredWindowAttributes(hwnd_, 0, 255, LWA_ALPHA);
    phase_ = Phase::Big;
    tilt_ = 0.0; // flat front view for the initial popup
    tickCount_ = 0;
    ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
    SetWindowPos(hwnd_, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    SetTimer(hwnd_, IDT_EVA_TICK, 40, nullptr);
    SetTimer(hwnd_, IDT_EVA_BIG, 2000, nullptr);
    InvalidateRect(hwnd_, nullptr, FALSE);
    bgm_.Play();
}

void EvaCountdownWindow::Hide()
{
    bgm_.Stop();
    if (hwnd_ && IsWindow(hwnd_)) {
        KillTimer(hwnd_, IDT_EVA_TICK);
        KillTimer(hwnd_, IDT_EVA_BIG);
        KillTimer(hwnd_, IDT_EVA_ANIM);
        DestroyWindow(hwnd_);
    }
    hwnd_ = nullptr;
    phase_ = Phase::Hidden;
    tilt_ = 0.0;
}

void EvaCountdownWindow::StartShrink()
{
    if (!hwnd_ || phase_ != Phase::Big)
        return;
    phase_ = Phase::Shrinking;
    GetWindowRect(hwnd_, &animFrom_);
    ComputeMiniRect(animTo_);
    animStart_ = GetTickCount64();
    // From here on the color key marks only the pixels outside the tilted
    // panel rectangle; the panel interior (including its black background)
    // stays opaque so the widget floats over the desktop as a solid plate.
    SetLayeredWindowAttributes(hwnd_, kColorKey, 0, LWA_COLORKEY);
    KillTimer(hwnd_, IDT_EVA_BIG);
    SetTimer(hwnd_, IDT_EVA_ANIM, 15, nullptr);
}

void EvaCountdownWindow::Animate()
{
    if (!hwnd_ || phase_ != Phase::Shrinking)
        return;
    const ULONGLONG duration = 520;
    const ULONGLONG elapsed = GetTickCount64() - animStart_;
    const double t = elapsed >= duration ? 1.0 : (double)elapsed / (double)duration;
    const double e = 1.0 - std::pow(1.0 - t, 3.0); // ease-out cubic
    auto Lerp = [e](int a, int b) { return a + (int)std::lround((double)(b - a) * e); };

    int l = Lerp(animFrom_.left, animTo_.left);
    int tp = Lerp(animFrom_.top, animTo_.top);
    int w = Lerp(animFrom_.right - animFrom_.left, animTo_.right - animTo_.left);
    int h = Lerp(animFrom_.bottom - animFrom_.top, animTo_.bottom - animTo_.top);
    tilt_ = e; // the panel tilts into the 3D perspective view as it shrinks
    if (t >= 1.0) {
        KillTimer(hwnd_, IDT_EVA_ANIM);
        phase_ = Phase::Mini;
        tilt_ = 1.0;
        l = animTo_.left;
        tp = animTo_.top;
        w = animTo_.right - animTo_.left;
        h = animTo_.bottom - animTo_.top;
    }
    SetWindowPos(hwnd_, HWND_TOPMOST, l, tp, w, h, SWP_NOACTIVATE);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void EvaCountdownWindow::Relayout()
{
    if (!hwnd_ || !IsWindow(hwnd_))
        return;
    if (phase_ == Phase::Big) {
        RECT r;
        ComputeBigRect(r);
        tilt_ = 0.0;
        SetWindowPos(hwnd_, HWND_TOPMOST, r.left, r.top, r.right - r.left, r.bottom - r.top,
                     SWP_NOACTIVATE);
    } else if (phase_ == Phase::Mini) {
        RECT r;
        ComputeMiniRect(r);
        tilt_ = 1.0;
        SetWindowPos(hwnd_, HWND_TOPMOST, r.left, r.top, r.right - r.left, r.bottom - r.top,
                     SWP_NOACTIVATE);
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

long long EvaCountdownWindow::RemainingCentis() const
{
    SYSTEMTIME now;
    GetLocalTime(&now);
    FILETIME nowFT;
    SystemTimeToFileTime(&now, &nowFT);
    ULARGE_INTEGER g, n;
    g.LowPart = deadlineFT_.dwLowDateTime;
    g.HighPart = deadlineFT_.dwHighDateTime;
    n.LowPart = nowFT.dwLowDateTime;
    n.HighPart = nowFT.dwHighDateTime;
    const long long diff = (long long)g.QuadPart - (long long)n.QuadPart;
    if (diff <= 0)
        return 0;
    return diff / 100000LL; // 100 ns ticks -> centiseconds
}

LRESULT CALLBACK EvaCountdownWindow::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    auto* self = reinterpret_cast<EvaCountdownWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        self = static_cast<EvaCountdownWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    if (self)
        return self->HandleMessage(hwnd, msg, wp, lp);
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT EvaCountdownWindow::HandleMessage(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd, &ps);
        RECT rc;
        GetClientRect(hwnd, &rc);
        const int w = rc.right - rc.left;
        const int h = rc.bottom - rc.top;
        if (w > 0 && h > 0) {
            // Double-buffered painting keeps the shrink animation flicker-free.
            HDC mem = CreateCompatibleDC(dc);
            HBITMAP bmp = CreateCompatibleBitmap(dc, w, h);
            if (mem && bmp) {
                HGDIOBJ oldBmp = SelectObject(mem, bmp);
                Paint(mem, w, h);
                BitBlt(dc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
                SelectObject(mem, oldBmp);
            }
            if (bmp)
                DeleteObject(bmp);
            if (mem)
                DeleteDC(mem);
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_TIMER:
        if (wp == IDT_EVA_BIG) {
            StartShrink();
            return 0;
        }
        if (wp == IDT_EVA_ANIM) {
            Animate();
            return 0;
        }
        if (wp == IDT_EVA_TICK) {
            // Re-assert topmost roughly once a second in case another app tries
            // to cover the widget.
            if (++tickCount_ >= 25) {
                tickCount_ = 0;
                if (hwnd_ && IsWindow(hwnd_))
                    SetWindowPos(hwnd_, HWND_TOPMOST, 0, 0, 0, 0,
                                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
                bgm_.Poll(); // loop the BGM when the track ends
            }
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        break;
    case WM_RBUTTONUP:
        // Right-click dismisses the EVA panel for this countdown cycle.
        Hide();
        return 0;
    case WM_DISPLAYCHANGE:
        Relayout();
        return 0;
    case WM_DESTROY:
        KillTimer(hwnd, IDT_EVA_TICK);
        KillTimer(hwnd, IDT_EVA_BIG);
        KillTimer(hwnd, IDT_EVA_ANIM);
        hwnd_ = nullptr;
        phase_ = Phase::Hidden;
        tilt_ = 0.0;
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void EvaCountdownWindow::Paint(HDC dc, int cw, int ch)
{
    if (cw <= 0 || ch <= 0)
        return;
    // tilt_ == 0: flat front view (big popup); tilt_ ramps to 1 during the
    // shrink animation and stays 1 for the small tilted top-right widget.
    if (tilt_ > 0.002) {
        if (RenderTilted(dc, cw, ch, tilt_))
            return;
    }
    DrawFlat(dc, cw, ch);
}

// Renders the flat design into an off-screen bitmap and warps it into the
// destination DC using the (optionally partially applied) CSS tilt homography.
bool EvaCountdownWindow::RenderTilted(HDC dc, int cw, int ch, double tilt)
{
    static const double kFlatN[4][2] = {{0.0, 0.0}, {1.0, 0.0}, {1.0, 1.0}, {0.0, 1.0}};
    static const double kCorners[4][2] = {
        {0.0, 0.0}, {kDesignW, 0.0}, {kDesignW, kDesignH}, {0.0, kDesignH}};
    // Normalized tilted quad: project the design corners with the CSS matrix
    // for a reference element, normalize to the projected bounding box, then
    // inset by kTiltPad so the tilted panel keeps a small margin in the window.
    const double refW = 1000.0;
    const double refH = refW * kDesignH / kDesignW;
    const Mat4 cssM = CssTiltMatrix(refW);
    PtD proj[4];
    double minX = 1e30, minY = 1e30, maxX = -1e30, maxY = -1e30;
    for (int i = 0; i < 4; ++i) {
        proj[i] = ProjectDesign(cssM, kCorners[i][0], kCorners[i][1], refW, refH);
        minX = (std::min)(minX, proj[i].x);
        maxX = (std::max)(maxX, proj[i].x);
        minY = (std::min)(minY, proj[i].y);
        maxY = (std::max)(maxY, proj[i].y);
    }
    const double bw = maxX - minX;
    const double bh = maxY - minY;
    PtD quad[4];
    for (int i = 0; i < 4; ++i) {
        const double tnx = kTiltPad + (proj[i].x - minX) / bw * (1.0 - 2.0 * kTiltPad);
        const double tny = kTiltPad + (proj[i].y - minY) / bh * (1.0 - 2.0 * kTiltPad);
        const double u = kFlatN[i][0] + (tnx - kFlatN[i][0]) * tilt;
        const double v = kFlatN[i][1] + (tny - kFlatN[i][1]) * tilt;
        quad[i] = {u * cw, v * ch};
    }
    const H3 fwd = SquareToQuad(quad);
    H3 inv;
    if (!Invert3(fwd, inv))
        return false;

    auto Map = [&fwd](double u, double v, double& ox, double& oy) {
        const double w = fwd.m[2][0] * u + fwd.m[2][1] * v + fwd.m[2][2];
        ox = (fwd.m[0][0] * u + fwd.m[0][1] * v + fwd.m[0][2]) / w;
        oy = (fwd.m[1][0] * u + fwd.m[1][1] * v + fwd.m[1][2]) / w;
    };

    // Pick a source resolution that keeps the most magnified part sharp.
    double maxScale = 0.0;
    const double eps = 0.01;
    for (int iu = 0; iu <= 4; ++iu) {
        for (int iv = 0; iv <= 4; ++iv) {
            double u = iu / 4.0, v = iv / 4.0;
            if (u > 0.99)
                u = 0.99;
            if (v > 0.99)
                v = 0.99;
            double x0, y0, x1, y1, x2, y2;
            Map(u, v, x0, y0);
            Map(u + eps, v, x1, y1);
            Map(u, v + eps, x2, y2);
            const double sx = std::hypot(x1 - x0, y1 - y0) / (eps * kDesignW);
            const double sy = std::hypot(x2 - x0, y2 - y0) / (eps * kDesignH);
            maxScale = (std::max)(maxScale, (std::max)(sx, sy));
        }
    }
    int srcW = (int)std::lround(kDesignW * maxScale * 1.08);
    if (srcW < 320)
        srcW = 320;
    if (srcW > 3400)
        srcW = 3400;
    const int srcH = (int)std::lround((double)srcW * kDesignH / kDesignW);

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = srcW;
    bmi.bmiHeader.biHeight = -srcH; // top-down
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    void* srcBits = nullptr;
    HBITMAP srcBmp = CreateDIBSection(dc, &bmi, DIB_RGB_COLORS, &srcBits, nullptr, 0);
    if (!srcBmp || !srcBits) {
        if (srcBmp)
            DeleteObject(srcBmp);
        return false;
    }
    HDC srcDC = CreateCompatibleDC(dc);
    if (!srcDC) {
        DeleteObject(srcBmp);
        return false;
    }
    HGDIOBJ oldSrc = SelectObject(srcDC, srcBmp);
    DrawFlat(srcDC, srcW, srcH);
    GdiFlush();
    SelectObject(srcDC, oldSrc);
    DeleteDC(srcDC);

    bmi.bmiHeader.biWidth = cw;
    bmi.bmiHeader.biHeight = -ch;
    void* dstBits = nullptr;
    HBITMAP dstBmp = CreateDIBSection(dc, &bmi, DIB_RGB_COLORS, &dstBits, nullptr, 0);
    if (!dstBmp || !dstBits) {
        DeleteObject(srcBmp);
        if (dstBmp)
            DeleteObject(dstBmp);
        return false;
    }

    DWORD* out = static_cast<DWORD*>(dstBits);
    // Start with the transparent color key; pixels inside the tilted quad are
    // overwritten with the rendered panel (opaque, black interior included).
    const DWORD keyPix = 0x00FF00FFu; // 0x00RRGGBB form of kColorKey
    std::fill(out, out + (size_t)cw * (size_t)ch, keyPix);
    const DWORD* src = static_cast<const DWORD*>(srcBits);
    const double i00 = inv.m[0][0], i01 = inv.m[0][1], i02 = inv.m[0][2];
    const double i10 = inv.m[1][0], i11 = inv.m[1][1], i12 = inv.m[1][2];
    const double i20 = inv.m[2][0], i21 = inv.m[2][1], i22 = inv.m[2][2];
    for (int y = 0; y < ch; ++y) {
        const double Y = y + 0.5;
        const double nx0 = i01 * Y + i02, ny0 = i11 * Y + i12, nw0 = i21 * Y + i22;
        DWORD* row = out + (size_t)y * cw;
        for (int x = 0; x < cw; ++x) {
            const double X = x + 0.5;
            const double w = i20 * X + nw0;
            if (std::fabs(w) < 1e-12)
                continue;
            const double u = (i00 * X + nx0) / w;
            if (u < 0.0 || u >= 1.0)
                continue;
            const double v = (i10 * X + ny0) / w;
            if (v < 0.0 || v >= 1.0)
                continue;
            row[x] = SampleBilinear(src, srcW, srcH, u * srcW - 0.5, v * srcH - 0.5);
        }
    }
    GdiFlush();

    HDC dstDC = CreateCompatibleDC(dc);
    if (dstDC) {
        HGDIOBJ oldDst = SelectObject(dstDC, dstBmp);
        BitBlt(dc, 0, 0, cw, ch, dstDC, 0, 0, SRCCOPY);
        SelectObject(dstDC, oldDst);
        DeleteDC(dstDC);
    }
    DeleteObject(dstBmp);
    DeleteObject(srcBmp);
    return true;
}

void EvaCountdownWindow::DrawFlat(HDC dc, int cw, int ch)
{
    if (cw <= 0 || ch <= 0)
        return;
    const double k = (std::min)((double)cw / kDesignW, (double)ch / kDesignH);
    auto X = [k](double v) { return (int)std::lround(v * k); };
    auto Y = X;

    const long long cs = RemainingCentis();
    const bool emergency = cs <= 6000; // last minute switches to DANGER / EMERGENCY
    const COLORREF primary = emergency ? kColorRed : kColorOrange;
    const COLORREF dotColor = emergency ? kColorRed : kColorLime;
    const bool blinkOn = ((GetTickCount64() / 330ULL) % 2ULL) == 0ULL;

    // 1. Black background.
    RECT full = {0, 0, cw, ch};
    FillRect(dc, &full, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));

    // 2. Gradient frame (comp-main path of the SVG), clipped and filled with
    //    a horizontally stretched 256px gradient strip.
    static const double kGradPoly[][2] = {
        {2100, 26},      {28, 26},        {28, 1079},      {265.74, 1079}, {347, 935},
        {500, 986},      {428, 1079},     {522.6, 1079},   {686, 899},     {1735, 899},
        {1735, 760},     {671, 760},      {511, 972},      {355, 918},     {666.27, 361.31},
        {667, 358.5},    {667, 273.4},    {661.62, 267.62}, {630.39, 265.39}, {625.01, 259.61},
        {625.01, 185.8}, {630.81, 180},   {1055.72, 180},  {1060.7, 182.83}, {1086.33, 225.93},
        {1091.31, 228.76}, {2099.01, 228.76}, {2099.01, 921}, {711, 921},  {711, 927},
        {2102, 927},     {2102, 26},
    };
    const int gradCount = (int)(sizeof(kGradPoly) / sizeof(kGradPoly[0]));
    POINT gp[gradCount];
    for (int i = 0; i < gradCount; ++i) {
        gp[i].x = X(kGradPoly[i][0]);
        gp[i].y = Y(kGradPoly[i][1]);
    }
    HRGN gradRgn = CreatePolygonRgn(gp, gradCount, ALTERNATE);
    if (gradRgn) {
        const int saved = SaveDC(dc);
        SelectClipRgn(dc, gradRgn);
        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = 256;
        bmi.bmiHeader.biHeight = 1;
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;
        void* bits = nullptr;
        HBITMAP gradBmp = CreateDIBSection(dc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (gradBmp && bits) {
            DWORD* px = static_cast<DWORD*>(bits);
            for (int i = 0; i < 256; ++i) {
                const COLORREF c = GradientColor(i / 255.0);
                px[i] = ((DWORD)GetRValue(c) << 16) | ((DWORD)GetGValue(c) << 8) |
                        (DWORD)GetBValue(c);
            }
            HDC gdc = CreateCompatibleDC(dc);
            if (gdc) {
                HGDIOBJ oldBmp = SelectObject(gdc, gradBmp);
                SetStretchBltMode(dc, HALFTONE);
                SetBrushOrgEx(dc, 0, 0, nullptr);
                StretchBlt(dc, X(28), Y(26), X(2102) - X(28), Y(1080) - Y(26), gdc, 0, 0, 256,
                           1, SRCCOPY);
                SelectObject(gdc, oldBmp);
                DeleteDC(gdc);
            }
        }
        if (gradBmp)
            DeleteObject(gradBmp);
        RestoreDC(dc, saved);
        DeleteObject(gradRgn);
    }
    // Black slot on the left side of the gradient (the SVG's second subpath).
    RECT slot = {X(49), Y(38), X(68), Y(1068)};
    FillRect(dc, &slot, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));

    // ---- drawing helpers (design coordinates -> device coordinates) ----
    auto FillRectD = [&](double x, double y, double w, double h, COLORREF c) {
        RECT r = {X(x), Y(y), X(x + w), Y(y + h)};
        HBRUSH b = CreateSolidBrush(c);
        FillRect(dc, &r, b);
        DeleteObject(b);
    };
    auto StrokeRectD = [&](double x, double y, double w, double h, COLORREF c, double widthDes) {
        const int pw = (std::max)(1, (int)std::lround(widthDes * k));
        HPEN pen = CreatePen(PS_SOLID, pw, c);
        HGDIOBJ oldPen = SelectObject(dc, pen);
        HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
        Rectangle(dc, X(x), Y(y), X(x + w), Y(y + h));
        SelectObject(dc, oldBrush);
        SelectObject(dc, oldPen);
        DeleteObject(pen);
    };
    auto LineD = [&](double x1, double y1, double x2, double y2, COLORREF c, double widthDes) {
        const int pw = (std::max)(1, (int)std::lround(widthDes * k));
        HPEN pen = CreatePen(PS_SOLID, pw, c);
        HGDIOBJ oldPen = SelectObject(dc, pen);
        MoveToEx(dc, X(x1), Y(y1), nullptr);
        LineTo(dc, X(x2), Y(y2));
        SelectObject(dc, oldPen);
        DeleteObject(pen);
    };
    // Baseline-anchored, horizontally condensed text: shrinks x-scale when the
    // natural width exceeds maxWDes (mirrors the SVG's scale(condense, 1)).
    auto DrawFit = [&](const wchar_t* text, double xDes, double baseYDes, double pxDes,
                       double maxWDes, COLORREF color, const wchar_t* face, int weight,
                       bool italic) {
        const int px = (std::max)(1, (int)std::lround(pxDes * k));
        HFONT f = CreateFontW(-px, 0, 0, 0, weight, italic ? TRUE : FALSE, FALSE, FALSE,
                              DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
                              ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_DONTCARE, face);
        if (!f)
            return;
        HGDIOBJ oldFont = SelectObject(dc, f);
        SIZE sz{};
        GetTextExtentPoint32W(dc, text, (int)wcslen(text), &sz);
        double sx = 1.0;
        const double target = maxWDes > 0 ? maxWDes * k : 0.0;
        if (target > 0.0 && sz.cx > target)
            sx = target / (double)sz.cx;
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, color);
        XFORM xf{};
        xf.eM11 = (FLOAT)sx;
        xf.eM12 = 0.0f;
        xf.eM21 = 0.0f;
        xf.eM22 = 1.0f;
        xf.eDx = (FLOAT)(xDes * k);
        xf.eDy = (FLOAT)(baseYDes * k);
        const int oldMode = SetGraphicsMode(dc, GM_ADVANCED);
        SetWorldTransform(dc, &xf);
        SetTextAlign(dc, TA_LEFT | TA_BASELINE);
        TextOutW(dc, 0, 0, text, (int)wcslen(text));
        XFORM identity{};
        identity.eM11 = 1.0f;
        identity.eM22 = 1.0f;
        SetWorldTransform(dc, &identity);
        SetGraphicsMode(dc, oldMode);
        SetTextAlign(dc, TA_LEFT | TA_TOP);
        SelectObject(dc, oldFont);
        DeleteObject(f);
    };

    // 3. Tick marks around the frame, on the gradient and inside the panel.
    static const double kTopBlackTicks[] = {98,   264,  430,  600,  761,  920, 1087,
                                            1257, 1416, 1582, 1749, 1919, 2079};
    for (double x : kTopBlackTicks)
        LineD(x, 32, x, 43, kColorBlack, 4);
    static const double kLeftBlackTicks[][2] = {
        {77, 139}, {77, 243}, {77, 344}, {77, 449}, {77, 550},
        {77, 654}, {77, 756}, {77, 860}, {77, 962},
    };
    for (const auto& t : kLeftBlackTicks)
        LineD(t[0], t[1], t[0] + 11, t[1], kColorBlack, 4);
    LineD(98, 1062, 98, 1073, kColorBlack, 4);
    LineD(265, 1062, 265, 1073, kColorBlack, 4);
    LineD(2089, 135, 2100, 135, kColorBlack, 4);
    static const SegD kBlackExtra[] = {
        {1783.96, 215.06, 1783.96, 226.39}, {1495.22, 215.07, 1495.22, 226.41},
        {1097.06, 213.71, 1097.06, 225.04}, {1058.06, 168.71, 1058.06, 180.04},
        {670.76, 164.9, 670.76, 176.23},    {627.76, 164.9, 627.76, 176.23},
        {614, 251.9, 614, 263.23},          {619.76, 251.9, 619.76, 263.23},
        {604, 193.3, 604, 204.64},          {610.02, 193.3, 610.02, 204.64},
        {653, 351.28, 653, 362.62},         {658.18, 351.28, 658.18, 362.62},
        {803, 773.7, 803, 785.04},          {808.27, 773.7, 808.27, 785.04},
        {1725, 775.19, 1725, 786.52},       {1730.37, 775.19, 1730.37, 786.52},
        {1725, 883.54, 1725, 894.87},       {1730.32, 883.54, 1730.32, 894.87},
        {677.33, 770.7, 677.33, 782.03},    {1675.77, 873.43, 1675.77, 884.76},
        {1517.77, 873.43, 1517.77, 884.76}, {1451.4, 873.29, 1451.4, 884.62},
        {1293.4, 873.29, 1293.4, 884.62},   {1226.1, 873.6, 1226.1, 884.94},
        {1068.1, 873.6, 1068.1, 884.94},    {1001, 873.36, 1001, 884.69},
        {843, 873.36, 843, 884.69},         {330.26, 930.53, 340.85, 934.59},
        {342.5, 909.34, 353.09, 913.4},     {502.5, 989.34, 513.09, 993.4},
        {516.5, 971.34, 527.09, 975.4},
    };
    for (const auto& s : kBlackExtra)
        LineD(s.x1, s.y1, s.x2, s.y2, kColorBlack, 4);

    static const double kTopTicks[] = {86,   109,  252,  275,  418,  441,  589,
                                       611,  748,  771,  909,  931,  1074, 1097,
                                       1245, 1268, 1405, 1427, 1570, 1593, 1736,
                                       1759, 1906, 1930, 2066, 2089};
    for (double x : kTopTicks)
        LineD(x, 10, x, 22, dotColor, 4);
    static const double kBottomTicks[] = {86, 109, 252, 275, 416, 439};
    for (double x : kBottomTicks)
        LineD(x, 1084, x, 1095, dotColor, 4);
    static const double kLeftTicks[] = {35, 139, 242, 345, 448, 550, 653, 756, 859, 962, 1070};
    for (double y : kLeftTicks)
        LineD(12, y, 24, y, dotColor, 4);
    static const SegD kGreenSlash[] = {
        {506.3, 964.04, 513.49, 955.28}, {490.39, 988.19, 483.41, 997.12},
        {350.75, 944.76, 345.05, 954.56}, {371.74, 906.76, 366.05, 916.56},
        {673.08, 377.4, 673.08, 388.73},  {751.71, 377.42, 751.71, 388.75},
    };
    for (const auto& s : kGreenSlash)
        LineD(s.x1, s.y1, s.x2, s.y2, dotColor, 4);

    // Amber status dots above the mode buttons.
    static const double kModeDots[][4] = {
        {816.48, 824.91, 770.0, 789.4},   {1034.08, 1042.51, 771.6, 791.0},
        {1258.72, 1267.15, 771.6, 791.0}, {1483.36, 1491.79, 771.6, 791.0},
        {1708.0, 1716.43, 771.6, 791.0},  {1928.37, 1936.8, 771.1, 790.6},
    };
    for (const auto& d : kModeDots) {
        LineD(d[0], d[2], d[0], d[3], primary, 4.5);
        LineD(d[1], d[2], d[1], d[3], primary, 4.5);
    }
    // Green (red in emergency) power indicator dots.
    static const double kPowerDots[][3] = {
        {1781, 271, 280},     {2066, 271, 280}, {1781, 451, 457}, {2066, 452, 457},
        {1781, 557, 563},     {2065, 556, 562}, {1781.67, 738, 746}, {2066, 738, 746},
    };
    for (const auto& d : kPowerDots)
        LineD(d[0], d[1], d[0], d[2], dotColor, 4.5);

    // 4. Purple line at the right edge, then the timer panel outline.
    LineD(2103, 26, 2102, 927, kColorPurple, 3);
    static const double kPanel[][2] = {
        {667.97, 361.22}, {666.71, 184.85}, {1052.5, 185.8}, {1086.6, 260},
        {2089, 261},      {2089, 783.5},    {770.6, 782.6},   {765.8, 777.8},
        {763.85, 393.37}, {672.4, 393.37},
    };
    {
        POINT pp[10];
        for (int i = 0; i < 10; ++i) {
            pp[i].x = X(kPanel[i][0]);
            pp[i].y = Y(kPanel[i][1]);
        }
        const int pw = (std::max)(1, (int)std::lround(3.0 * k));
        HPEN pen = CreatePen(PS_SOLID, pw, primary);
        HGDIOBJ oldPen = SelectObject(dc, pen);
        HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
        Polygon(dc, pp, 10);
        SelectObject(dc, oldBrush);
        SelectObject(dc, oldPen);
        DeleteObject(pen);
    }

    // 5. Hazard stripes inside the INTERNAL / EXTERNAL boxes.
    auto Hazard = [&](double rx, double ry, double rw, double rh) {
        const int saved = SaveDC(dc);
        IntersectClipRect(dc, X(rx), Y(ry), X(rx + rw), Y(ry + rh));
        RECT r = {X(rx), Y(ry), X(rx + rw), Y(ry + rh)};
        FillRect(dc, &r, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
        HBRUSH red = CreateSolidBrush(kColorRed);
        HGDIOBJ ob = SelectObject(dc, red);
        HGDIOBJ op = SelectObject(dc, GetStockObject(NULL_PEN));
        for (double off = -rh; off < rw; off += 46.0) {
            POINT p[4] = {{X(rx + off), Y(ry + rh)},
                          {X(rx + off + 23), Y(ry + rh)},
                          {X(rx + off + 23 + rh), Y(ry)},
                          {X(rx + off + rh), Y(ry)}};
            Polygon(dc, p, 4);
        }
        SelectObject(dc, op);
        SelectObject(dc, ob);
        DeleteObject(red);
        RestoreDC(dc, saved);
    };

    // 6. Power panel boxes and labels. While counting down (RACING) the
    //    external box is hidden, matching the original timer; the emergency
    //    state shows both sources like the reference screenshot.
    const bool showExternal = emergency;
    if (showExternal) {
        Hazard(2001, 568, 65, 163);
        StrokeRectD(1780, 566, 287, 166, primary, 2.5);
        DrawFit(str::kEvaJpExternal, 1786, 668, 104, 205, primary, str::kEvaJpFont, FW_BOLD,
                false);
        DrawFit(str::kEvaEnExternal, 1791, 724, 39, 205, primary, str::kEvaLabelFont, FW_BOLD,
                false);
    }
    Hazard(2001, 282, 65, 163);
    StrokeRectD(1781, 281, 286, 166, primary, 2.5);
    StrokeRectD(1780, 460, 287, 93, primary, 2.5);
    DrawFit(str::kEvaJpInternal, 1786, 384, 104, 210, primary, str::kEvaJpFont, FW_BOLD, false);
    DrawFit(str::kEvaEnInternal, 1792, 439, 40, 205, primary, str::kEvaLabelFont, FW_BOLD,
            false);
    DrawFit(str::kEvaJpSystem, 1788, 514, 40, 270, primary, str::kEvaJpFont, FW_BOLD, false);
    DrawFit(str::kEvaEnSystem, 1795, 546, 25, 262, primary, str::kEvaLabelFont, FW_BOLD, false);

    // 7. "活動限界まで あと ACTIVE TIME REMAINING:" labels. They are kept
    //    clear of the panel border lines: 活動限界まで sits inside the raised
    //    tab (left of the notch diagonal), and ACTIVE TIME REMAINING sits
    //    below the horizontal top border at y=260 instead of being crossed by
    //    it.
    DrawFit(str::kEvaJpActive1, 680, 267, 88, 222, primary, str::kEvaJpFont, FW_BOLD, false);
    DrawFit(str::kEvaJpActive2, 912, 267, 88, 138, primary, str::kEvaJpFont, FW_BOLD, false);
    DrawFit(str::kEvaJpAfter, 686, 348, 58, 88, primary, str::kEvaJpFont, FW_BOLD, false);
    DrawFit(str::kEvaEnActive, 1092, 306, 37, 600, primary, str::kEvaLabelFont, FW_BOLD,
            false);

    // 8. Digital countdown MM:SS:CC (tall 7-segment style, condensed to fit).
    const long long totalSec = cs / 100;
    const long long centis = cs % 100;
    const long long minutes = totalSec / 60;
    const int seconds = (int)(totalSec % 60);
    wchar_t timeText[32];
    if (minutes < 10)
        swprintf(timeText, 32, L"%lld:%02d", minutes, seconds);
    else
        swprintf(timeText, 32, L"%02lld:%02d", minutes, seconds);
    wchar_t csText[16];
    swprintf(csText, 16, L":%02lld", centis);
    DrawFit(timeText, 780, 738, 580, 640, primary, str::kEvaDigitFont, FW_NORMAL, true);
    DrawFit(csText, 1425, 740, 420, 345, primary, str::kEvaDigitFont, FW_NORMAL, true);

    // 9. Mode buttons (black-filled boxes over the gradient band; RACING bar
    //    while counting down, blinking DANGER box in the last minute).
    auto ModeBox = [&](double bx, double by, double bw, double bh) {
        FillRectD(bx, by, bw, bh, kColorBlack);
        StrokeRectD(bx, by, bw, bh, primary, 2.5);
    };
    ModeBox(840.08, 778.57, 165, 90.25);
    ModeBox(1064.72, 778.57, 165, 90.25);
    ModeBox(1289.36, 778.57, 165, 90.25);
    ModeBox(1514, 778.57, 165, 90.25);
    if (!emergency)
        FillRectD(1519, 832, 154, 27, kColorRed);
    DrawFit(str::kEvaStop, 855, 818, 46, 140, primary, str::kEvaLabelFont, FW_BOLD, false);
    DrawFit(str::kEvaSlow, 1083, 821, 46, 135, primary, str::kEvaLabelFont, FW_BOLD, false);
    DrawFit(str::kEvaNormal, 1299, 822, 44, 145, primary, str::kEvaLabelFont, FW_BOLD, false);
    DrawFit(str::kEvaRacing, 1523, 821, 46, 142, primary, str::kEvaLabelFont, FW_BOLD, false);
    if (!emergency || blinkOn) {
        FillRectD(1748.78, 778.89, 165, 90.25, kColorBlack);
        StrokeRectD(1748.78, 778.89, 165, 90.25, primary, 2.5);
        DrawFit(str::kEvaDanger, 1754, 824, 40, 148, primary, str::kEvaLabelFont, FW_BOLD,
                false);
        DrawFit(str::kEvaEmergency, 1754, 862, 33, 148, primary, str::kEvaLabelFont, FW_BOLD,
                false);
    }
    (void)Y;
}
