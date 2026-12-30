#include "settingsdlg.h"

#include <commdlg.h>
#include <commctrl.h>
#include <windowsx.h>

#include <cstdio>
#include <cstdlib>
#include <cwchar>

#include "app.h"
#include "resource.h"
#include "strings.h"
#include "util.h"

namespace {

// Logical (96 dpi) layout
constexpr int kDlgW = 340;
constexpr int kDlgH = 448;
constexpr int kMargin = 12;
constexpr int kButtonW = 80;
constexpr int kButtonH = 26;
constexpr int kDtpW = 90;
constexpr int kDtpH = 24;
constexpr int kBmgBrowseW = 84;
constexpr int kBmgPlayW = 34;
constexpr int kBmgBtnGap = 4;

HWND s_openDialog = nullptr;

void TrimInPlace(wchar_t* s)
{
    wchar_t* start = s;
    while (*start == L' ' || *start == L'\t')
        ++start;
    if (start != s)
        std::wmemmove(s, start, std::wcslen(start) + 1);
    size_t n = std::wcslen(s);
    while (n > 0 && (s[n - 1] == L' ' || s[n - 1] == L'\t'))
        s[--n] = L'\0';
}

void SetDtpTime(HWND dtp, int minutes)
{
    SYSTEMTIME st;
    GetLocalTime(&st);
    st.wHour = (WORD)(minutes / 60);
    st.wMinute = (WORD)(minutes % 60);
    st.wSecond = 0;
    st.wMilliseconds = 0;
    DateTime_SetSystemtime(dtp, GDT_VALID, &st);
}

int GetDtpMinutes(HWND dtp)
{
    SYSTEMTIME st{};
    if ((int)DateTime_GetSystemtime(dtp, &st) == GDT_ERROR)
        return -1;
    return st.wHour * 60 + st.wMinute;
}

bool ParseEvaMinutes(HWND hwnd, int& out)
{
    wchar_t buf[16] = {};
    GetWindowTextW(GetDlgItem(hwnd, IDC_EVA_MINUTES), buf, 16);
    wchar_t* end = nullptr;
    long v = wcstol(buf, &end, 10);
    if (end == buf)
        return false;
    while (*end == L' ')
        ++end;
    if (*end != L'\0')
        return false;
    if (v < 1 || v > App::kMaxEvaLeadMin)
        return false;
    out = (int)v;
    return true;
}

} // namespace

class SettingsDialog {
public:
    INT_PTR Show(HWND owner, App& app);

private:
    static LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
    LRESULT HandleMessage(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    void CreateControls(UINT dpi);
    void SetMessageText(const wchar_t* text);
    void RefreshInfo();
    void UpdateBgControls();  // enable/disable the color swatch
    void UpdateEvaControls(); // enable/disable the EVA lead-minutes and BGM controls
    void UpdateBgmPlayButton(); // play/stop label + enabled state
    void SetEvaMinutesText(int minutes);
    void ChooseBgColor();     // system color picker, updates the working copy
    void BrowseBgm();         // pick the optional EVA background music file
    void ToggleBgmPreview();  // play/stop the selected BGM in the dialog
    void StopBgmPreview();
    bool OnOk();
    void OnReset();
    void Finish(INT_PTR result);

    HWND hwnd_ = nullptr;
    HWND owner_ = nullptr;
    App* app_ = nullptr;
    HFONT font_ = nullptr;
    HFONT glyphPlayFont_ = nullptr; // Segoe MDL2 Assets for the play glyph
    HFONT glyphStopFont_ = nullptr; // slightly smaller so the full-em stop square
                                    // matches the play triangle's height
    HACCEL accel_ = nullptr;
    HWND tooltip_ = nullptr;
    INT_PTR result_ = 0;
    // Working copies of the background setting; applied only on OK.
    bool bgSel_ = false;
    COLORREF bgColorSel_ = CountdownWindow::kDefaultBgColor;
    // Working copies of the EVA countdown settings; applied only on OK.
    bool evaSel_ = false;
    int evaMinSel_ = App::kDefaultEvaLeadMin;
    wchar_t evaBgmSel_[kBgmPathMax] = {};
    bool evaBgmLoopSel_ = true;
    BgmPlayer bgmPreview_;
    bool bgmPreviewPlaying_ = false;
};

void ShowSettingsDialog(HWND owner, App& app)
{
    if (s_openDialog && IsWindow(s_openDialog)) {
        SetForegroundWindow(s_openDialog);
        return;
    }
    SettingsDialog dlg;
    dlg.Show(owner, app);
}

INT_PTR SettingsDialog::Show(HWND owner, App& app)
{
    owner_ = owner;
    app_ = &app;
    HINSTANCE inst = GetModuleHandleW(nullptr);
    UINT dpi = GetUiDpi();

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.lpszClassName = str::kSettingsClass;
    wc.hIcon = static_cast<HICON>(
        LoadImageW(inst, MAKEINTRESOURCEW(IDI_TTSG), IMAGE_ICON, 0, 0, LR_DEFAULTSIZE));
    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return 0;

    // Client rect -> window rect, centered on the primary work area.
    RECT rc = {0, 0, MulDiv(kDlgW, dpi, 96), MulDiv(kDlgH, dpi, 96)};
    AdjustWindowRectEx(&rc, WS_CAPTION | WS_SYSMENU, FALSE, WS_EX_DLGMODALFRAME);
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    const int winW = rc.right - rc.left;
    const int winH = rc.bottom - rc.top;
    const int x = (work.left + work.right) / 2 - winW / 2;
    const int y = (work.top + work.bottom) / 2 - winH / 2;

    hwnd_ = CreateWindowExW(WS_EX_DLGMODALFRAME, str::kSettingsClass, str::kSettingsTitle,
                            WS_CAPTION | WS_SYSMENU, x, y, winW, winH, owner, nullptr, inst,
                            this);
    if (!hwnd_)
        return 0;
    s_openDialog = hwnd_;

    NONCLIENTMETRICSW ncm{};
    ncm.cbSize = sizeof(ncm);
    if (SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0)) {
        font_ = CreateFontIndirectW(&ncm.lfMessageFont);
        LOGFONTW lf = ncm.lfMessageFont;
        lf.lfWeight = FW_NORMAL;
        lf.lfItalic = FALSE;
        lf.lfUnderline = FALSE;
        lf.lfStrikeOut = FALSE;
        wcsncpy(lf.lfFaceName, str::kEvaBgmGlyphFont, LF_FACESIZE);
        lf.lfFaceName[LF_FACESIZE - 1] = L'\0';
        lf.lfHeight = -MulDiv(12, dpi, 96);
        glyphPlayFont_ = CreateFontIndirectW(&lf);
        lf.lfHeight = -MulDiv(10, dpi, 96);
        glyphStopFont_ = CreateFontIndirectW(&lf);
    }
    SendMessageW(hwnd_, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);

    CreateControls(dpi);
    SetDtpTime(GetDlgItem(hwnd_, IDC_START), app_->StartMin());
    SetDtpTime(GetDlgItem(hwnd_, IDC_END), app_->EndMin());
    SetDtpTime(GetDlgItem(hwnd_, IDC_DURATION), app_->DurationMin());
    Button_SetCheck(GetDlgItem(hwnd_, IDC_AUTORUN), App::AutorunEnabled() ? BST_CHECKED
                                                                          : BST_UNCHECKED);
    bgSel_ = app_->BgEnabled();
    bgColorSel_ = app_->BgColor();
    Button_SetCheck(GetDlgItem(hwnd_, IDC_BG_ENABLED), bgSel_ ? BST_CHECKED : BST_UNCHECKED);
    UpdateBgControls();
    evaSel_ = app_->EvaEnabled();
    evaMinSel_ = app_->EvaLeadMin();
    wcsncpy(evaBgmSel_, app_->EvaBgmPath(), kBgmPathMax);
    evaBgmSel_[kBgmPathMax - 1] = L'\0';
    evaBgmLoopSel_ = app_->EvaBgmLoop();
    bgmPreview_.SetLoop(evaBgmLoopSel_);
    Button_SetCheck(GetDlgItem(hwnd_, IDC_EVA_ENABLED), evaSel_ ? BST_CHECKED : BST_UNCHECKED);
    SetEvaMinutesText(evaMinSel_);
    SetWindowTextW(GetDlgItem(hwnd_, IDC_EVA_BGM), evaBgmSel_);
    Button_SetCheck(GetDlgItem(hwnd_, IDC_EVA_BGM_LOOP),
                    evaBgmLoopSel_ ? BST_CHECKED : BST_UNCHECKED);
    UpdateEvaControls();
    SetMessageText(app_->Message());
    RefreshInfo();

    ACCEL accel[] = {
        {FVIRTKEY, VK_RETURN, IDC_OK},
        {FVIRTKEY, VK_ESCAPE, IDC_CANCEL},
    };
    accel_ = CreateAcceleratorTableW(accel, 2);

    SetTimer(hwnd_, IDT_DLG, 1000, nullptr);
    EnableWindow(owner_, FALSE);
    ShowWindow(hwnd_, SW_SHOW);
    SetForegroundWindow(hwnd_);

    MSG msg{};
    bool quit = false;
    while (IsWindow(hwnd_)) {
        if (GetMessageW(&msg, nullptr, 0, 0) <= 0) {
            quit = true;
            break;
        }
        if (TranslateAcceleratorW(hwnd_, accel_, &msg))
            continue;
        if (!IsDialogMessageW(hwnd_, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    // Do not swallow WM_QUIT: hand it back to the outer message loop.
    if (quit)
        PostQuitMessage((int)msg.wParam);

    if (accel_)
        DestroyAcceleratorTable(accel_);
    if (font_)
        DeleteObject(font_);
    if (glyphPlayFont_)
        DeleteObject(glyphPlayFont_);
    if (glyphStopFont_)
        DeleteObject(glyphStopFont_);
    if (owner_ && IsWindow(owner_)) {
        EnableWindow(owner_, TRUE);
        SetForegroundWindow(owner_);
    }
    return result_;
}

void SettingsDialog::CreateControls(UINT dpi)
{
    auto S = [&](int v) { return MulDiv(v, dpi, 96); };
    const DWORD child = WS_CHILD | WS_VISIBLE;

    HWND ctl = CreateWindowExW(0, L"STATIC", str::kLabelRange, child | SS_LEFT, S(kMargin),
                               S(14), S(200), S(17), hwnd_, nullptr, nullptr, nullptr);
    CreateWindowExW(0, L"STATIC", str::kLabelFrom, child | SS_LEFT, S(kMargin), S(41), S(20),
                    S(17), hwnd_, nullptr, nullptr, nullptr);
    ctl = CreateWindowExW(0, DATETIMEPICK_CLASSW, L"",
                          child | WS_TABSTOP | WS_BORDER | DTS_TIMEFORMAT | DTS_UPDOWN, S(40),
                          S(38), S(kDtpW), S(kDtpH), hwnd_,
                          reinterpret_cast<HMENU>(IDC_START), nullptr, nullptr);
    CreateWindowExW(0, L"STATIC", str::kLabelTo, child | SS_LEFT, S(140), S(41), S(20), S(17),
                    hwnd_, nullptr, nullptr, nullptr);
    ctl = CreateWindowExW(0, DATETIMEPICK_CLASSW, L"",
                          child | WS_TABSTOP | WS_BORDER | DTS_TIMEFORMAT | DTS_UPDOWN, S(165),
                          S(38), S(kDtpW), S(kDtpH), hwnd_, reinterpret_cast<HMENU>(IDC_END),
                          nullptr, nullptr);
    CreateWindowExW(0, L"STATIC", str::kLabelDuration, child | SS_LEFT, S(kMargin), S(79),
                    S(100), S(17), hwnd_, nullptr, nullptr, nullptr);
    ctl = CreateWindowExW(0, DATETIMEPICK_CLASSW, L"",
                          child | WS_TABSTOP | WS_BORDER | DTS_TIMEFORMAT | DTS_UPDOWN, S(110),
                          S(76), S(kDtpW), S(kDtpH), hwnd_,
                          reinterpret_cast<HMENU>(IDC_DURATION), nullptr, nullptr);
    CreateWindowExW(0, L"STATIC", str::kLabelMessage, child | SS_LEFT, S(kMargin), S(110),
                    S(100), S(17), hwnd_, nullptr, nullptr, nullptr);
    // Editable combo box: pick a built-in reminder message or type a custom one.
    // Height covers the edit field plus the drop-down list.
    ctl = CreateWindowExW(0, WC_COMBOBOXW, L"",
                          child | WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWN | CBS_AUTOHSCROLL,
                          S(110), S(107), S(kDlgW - kMargin - 110), S(120), hwnd_,
                          reinterpret_cast<HMENU>(IDC_MESSAGE), nullptr, nullptr);
    SendMessageW(ctl, CB_LIMITTEXT, App::kMaxMessageLen - 1, 0);
    for (const wchar_t* m : str::kBuiltinMsgs)
        SendMessageW(ctl, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(m));
    CreateWindowExW(0, L"STATIC", L"", child | SS_ETCHEDHORZ, S(kMargin), S(146), S(kDlgW - 24),
                    S(8), hwnd_, nullptr, nullptr, nullptr);
    CreateWindowExW(0, L"STATIC", str::kLabelBoot, child | SS_LEFT, S(kMargin), S(162), S(80),
                    S(17), hwnd_, nullptr, nullptr, nullptr);
    ctl = CreateWindowExW(0, L"STATIC", L"", child | SS_LEFT, S(100), S(162), S(200), S(17),
                          hwnd_, reinterpret_cast<HMENU>(IDC_BOOT_VALUE), nullptr, nullptr);
    CreateWindowExW(0, L"STATIC", str::kLabelRemain, child | SS_LEFT, S(kMargin), S(188),
                    S(80), S(17), hwnd_, nullptr, nullptr, nullptr);
    ctl = CreateWindowExW(0, L"STATIC", L"", child | SS_LEFT, S(100), S(188), S(200), S(17),
                          hwnd_, reinterpret_cast<HMENU>(IDC_REMAIN_VALUE), nullptr, nullptr);
    CreateWindowExW(0, L"STATIC", L"", child | SS_ETCHEDHORZ, S(kMargin), S(220), S(kDlgW - 24),
                    S(8), hwnd_, nullptr, nullptr, nullptr);
    ctl = CreateWindowExW(0, L"BUTTON", str::kAutorun, child | WS_TABSTOP | BS_AUTOCHECKBOX,
                          S(kMargin), S(232), S(200), S(20), hwnd_,
                          reinterpret_cast<HMENU>(IDC_AUTORUN), nullptr, nullptr);
    ctl = CreateWindowExW(0, L"BUTTON", str::kBgCheck, child | WS_TABSTOP | BS_AUTOCHECKBOX,
                          S(kMargin), S(258), S(150), S(20), hwnd_,
                          reinterpret_cast<HMENU>(IDC_BG_ENABLED), nullptr, nullptr);
    // Color swatch: owner-drawn in WM_DRAWITEM, filled with the chosen color.
    ctl = CreateWindowExW(0, L"BUTTON", L"", child | WS_TABSTOP | BS_OWNERDRAW, S(170), S(256),
                          S(36), S(22), hwnd_, reinterpret_cast<HMENU>(IDC_BG_COLOR), nullptr,
                          nullptr);
    CreateWindowExW(0, L"STATIC", L"", child | SS_ETCHEDHORZ, S(kMargin), S(286), S(kDlgW - 24),
                    S(8), hwnd_, nullptr, nullptr, nullptr);
    ctl = CreateWindowExW(0, L"BUTTON", str::kEvaCheck, child | WS_TABSTOP | BS_AUTOCHECKBOX,
                          S(kMargin), S(298), S(220), S(20), hwnd_,
                          reinterpret_cast<HMENU>(IDC_EVA_ENABLED), nullptr, nullptr);
    CreateWindowExW(0, L"STATIC", str::kEvaLeadBefore, child | SS_LEFT, S(kMargin + 16), S(324),
                    S(32), S(17), hwnd_, nullptr, nullptr, nullptr);
    ctl = CreateWindowExW(0, L"EDIT", L"",
                          child | WS_TABSTOP | WS_BORDER | ES_NUMBER | ES_CENTER, S(kMargin + 52),
                          S(320), S(44), S(22), hwnd_,
                          reinterpret_cast<HMENU>(IDC_EVA_MINUTES), nullptr, nullptr);
    SendMessageW(ctl, EM_SETLIMITTEXT, 4, 0);
    CreateWindowExW(0, L"STATIC", str::kEvaLeadAfter, child | SS_LEFT, S(kMargin + 104), S(324),
                    S(210), S(17), hwnd_, nullptr, nullptr, nullptr);
    ctl = CreateWindowExW(0, L"BUTTON", str::kEvaBgmBrowse,
                          child | WS_TABSTOP | BS_PUSHBUTTON, S(kMargin + 16), S(347),
                          S(kBmgBrowseW), S(24), hwnd_,
                          reinterpret_cast<HMENU>(IDC_EVA_BGM_BROWSE), nullptr, nullptr);
    ctl = CreateWindowExW(0, L"EDIT", L"",
                          child | WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL,
                          S(kMargin + 16 + kBmgBrowseW + kBmgBtnGap), S(348),
                          S(kDlgW - kMargin - (kMargin + 16 + kBmgBrowseW + kBmgBtnGap) -
                            kBmgBtnGap - kBmgPlayW),
                          S(22), hwnd_, reinterpret_cast<HMENU>(IDC_EVA_BGM), nullptr, nullptr);
    SendMessageW(ctl, EM_SETLIMITTEXT, kBgmPathMax - 1, 0);
    ctl = CreateWindowExW(0, L"BUTTON", str::kEvaBgmPlayGlyph,
                          child | WS_TABSTOP | BS_PUSHBUTTON,
                          S(kDlgW - kMargin - kBmgPlayW), S(347), S(kBmgPlayW), S(24), hwnd_,
                          reinterpret_cast<HMENU>(IDC_EVA_BGM_PLAY), nullptr, nullptr);
    ctl = CreateWindowExW(0, L"BUTTON", str::kEvaBgmLoop, child | WS_TABSTOP | BS_AUTOCHECKBOX,
                          S(kMargin + 16), S(376), S(200), S(20), hwnd_,
                          reinterpret_cast<HMENU>(IDC_EVA_BGM_LOOP), nullptr, nullptr);
    ctl = CreateWindowExW(0, L"BUTTON", str::kReset, child | WS_TABSTOP | BS_PUSHBUTTON,
                          S(kMargin), S(kDlgH - kMargin - kButtonH), S(kButtonW), S(kButtonH),
                          hwnd_, reinterpret_cast<HMENU>(IDC_RESET), nullptr, nullptr);
    ctl = CreateWindowExW(0, L"BUTTON", str::kOk,
                          child | WS_TABSTOP | BS_DEFPUSHBUTTON, S(kDlgW - kMargin - kButtonW),
                          S(kDlgH - kMargin - kButtonH), S(kButtonW), S(kButtonH), hwnd_,
                          reinterpret_cast<HMENU>(IDC_OK), nullptr, nullptr);
    ctl = CreateWindowExW(0, L"BUTTON", str::kCancel, child | WS_TABSTOP | BS_PUSHBUTTON,
                          S(kDlgW - kMargin - kButtonW * 2 - 10),
                          S(kDlgH - kMargin - kButtonH), S(kButtonW), S(kButtonH), hwnd_,
                          reinterpret_cast<HMENU>(IDC_CANCEL), nullptr, nullptr);

    if (font_) {
        for (HWND c = GetWindow(hwnd_, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT))
            SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
    }
    if (glyphPlayFont_)
        SendMessageW(GetDlgItem(hwnd_, IDC_EVA_BGM_PLAY), WM_SETFONT,
                     reinterpret_cast<WPARAM>(glyphPlayFont_), TRUE);

    // Tooltips for the Reset button, the color swatch and the BGM play button.
    tooltip_ = CreateWindowExW(0, TOOLTIPS_CLASSW, nullptr, WS_POPUP | TTS_ALWAYSTIP,
                               CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
                               hwnd_, nullptr, nullptr, nullptr);
    if (tooltip_) {
        SendMessageW(tooltip_, TTM_SETMAXTIPWIDTH, 0, S(260)); // wrap long text
        TOOLINFOW ti{};
        ti.cbSize = sizeof(ti);
        ti.uFlags = TTF_SUBCLASS | TTF_IDISHWND;
        ti.hwnd = hwnd_;
        ti.uId = reinterpret_cast<UINT_PTR>(GetDlgItem(hwnd_, IDC_RESET));
        GetClientRect(reinterpret_cast<HWND>(ti.uId), &ti.rect);
        ti.lpszText = const_cast<LPWSTR>(str::kResetTip);
        SendMessageW(tooltip_, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&ti));
        ti.uId = reinterpret_cast<UINT_PTR>(GetDlgItem(hwnd_, IDC_BG_COLOR));
        GetClientRect(reinterpret_cast<HWND>(ti.uId), &ti.rect);
        ti.lpszText = const_cast<LPWSTR>(str::kBgColorTip);
        SendMessageW(tooltip_, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&ti));
        ti.uId = reinterpret_cast<UINT_PTR>(GetDlgItem(hwnd_, IDC_EVA_BGM_PLAY));
        GetClientRect(reinterpret_cast<HWND>(ti.uId), &ti.rect);
        ti.lpszText = const_cast<LPWSTR>(str::kEvaBgmPlay);
        SendMessageW(tooltip_, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&ti));
    }
    (void)ctl;
}

void SettingsDialog::SetMessageText(const wchar_t* text)
{
    HWND combo = GetDlgItem(hwnd_, IDC_MESSAGE);
    SetWindowTextW(combo, text);
    // Select the matching built-in item when there is one; for custom text the
    // edit field simply keeps what SetWindowTextW put there.
    ComboBox_SelectString(combo, -1, text);
}

void SettingsDialog::RefreshInfo()
{
    wchar_t buf[32];
    app_->FormatBootTime(buf, 32);
    SetWindowTextW(GetDlgItem(hwnd_, IDC_BOOT_VALUE), buf);
    app_->FormatRemaining(buf, 32);
    SetWindowTextW(GetDlgItem(hwnd_, IDC_REMAIN_VALUE), buf);
}

void SettingsDialog::UpdateBgControls()
{
    // The picker is only meaningful while the background plate is enabled.
    EnableWindow(GetDlgItem(hwnd_, IDC_BG_COLOR), bgSel_ ? TRUE : FALSE);
}

void SettingsDialog::UpdateEvaControls()
{
    const BOOL enable = evaSel_ ? TRUE : FALSE;
    EnableWindow(GetDlgItem(hwnd_, IDC_EVA_MINUTES), enable);
    EnableWindow(GetDlgItem(hwnd_, IDC_EVA_BGM), enable);
    EnableWindow(GetDlgItem(hwnd_, IDC_EVA_BGM_BROWSE), enable);
    EnableWindow(GetDlgItem(hwnd_, IDC_EVA_BGM_LOOP), enable);
    UpdateBgmPlayButton();
}

void SettingsDialog::UpdateBgmPlayButton()
{
    if (!hwnd_ || !IsWindow(hwnd_))
        return;
    HWND btn = GetDlgItem(hwnd_, IDC_EVA_BGM_PLAY);
    SetWindowTextW(btn, bgmPreviewPlaying_ ? str::kEvaBgmStopGlyph : str::kEvaBgmPlayGlyph);
    HFONT glyphFont = bgmPreviewPlaying_ ? glyphStopFont_ : glyphPlayFont_;
    if (glyphFont)
        SendMessageW(btn, WM_SETFONT, reinterpret_cast<WPARAM>(glyphFont), TRUE);
    if (tooltip_) {
        TOOLINFOW ti{};
        ti.cbSize = sizeof(ti);
        ti.uFlags = TTF_IDISHWND;
        ti.hwnd = hwnd_;
        ti.uId = reinterpret_cast<UINT_PTR>(btn);
        ti.lpszText = const_cast<LPWSTR>(bgmPreviewPlaying_ ? str::kEvaBgmStop : str::kEvaBgmPlay);
        SendMessageW(tooltip_, TTM_UPDATETIPTEXTW, 0, reinterpret_cast<LPARAM>(&ti));
    }
    wchar_t path[kBgmPathMax] = {};
    GetWindowTextW(GetDlgItem(hwnd_, IDC_EVA_BGM), path, kBgmPathMax);
    TrimInPlace(path);
    EnableWindow(btn, (evaSel_ && path[0] != L'\0') ? TRUE : FALSE);
}

void SettingsDialog::StopBgmPreview()
{
    bgmPreview_.Stop();
    if (bgmPreviewPlaying_) {
        bgmPreviewPlaying_ = false;
        UpdateBgmPlayButton();
    }
}

void SettingsDialog::ToggleBgmPreview()
{
    if (bgmPreviewPlaying_) {
        StopBgmPreview();
        return;
    }
    wchar_t path[kBgmPathMax] = {};
    GetWindowTextW(GetDlgItem(hwnd_, IDC_EVA_BGM), path, kBgmPathMax);
    TrimInPlace(path);
    if (path[0] == L'\0')
        return;
    bgmPreview_.SetPath(path);
    bgmPreview_.SetLoop(evaBgmLoopSel_);
    if (!bgmPreview_.Play()) {
        MessageBoxW(hwnd_, str::kEvaBgmError, str::kAppName, MB_OK | MB_ICONWARNING);
        return;
    }
    bgmPreviewPlaying_ = true;
    UpdateBgmPlayButton();
}

void SettingsDialog::SetEvaMinutesText(int minutes)
{
    wchar_t buf[16];
    swprintf(buf, 16, L"%d", minutes);
    buf[15] = L'\0';
    SetWindowTextW(GetDlgItem(hwnd_, IDC_EVA_MINUTES), buf);
}

void SettingsDialog::ChooseBgColor()
{
    // Starter palette (rest of the 16 slots default to black).
    static COLORREF customColors[16] = {
        RGB(45, 45, 48),  RGB(64, 64, 64),   RGB(128, 128, 128), RGB(255, 255, 255),
        RGB(0, 96, 160),  RGB(0, 128, 64),   RGB(128, 0, 128),   RGB(191, 0, 255),
    };
    CHOOSECOLORW cc{};
    cc.lStructSize = sizeof(cc);
    cc.hwndOwner = hwnd_;
    cc.lpCustColors = customColors;
    cc.Flags = CC_RGBINIT;
    cc.rgbResult = bgColorSel_;
    if (ChooseColorW(&cc)) {
        bgColorSel_ = cc.rgbResult; // applied to the widget only on OK
        InvalidateRect(GetDlgItem(hwnd_, IDC_BG_COLOR), nullptr, TRUE);
    }
}

void SettingsDialog::BrowseBgm()
{
    wchar_t file[kBgmPathMax] = {};
    GetWindowTextW(GetDlgItem(hwnd_, IDC_EVA_BGM), file, kBgmPathMax);
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd_;
    ofn.lpstrFilter = str::kEvaBgmFilter;
    ofn.nFilterIndex = 1;
    ofn.lpstrFile = file;
    ofn.nMaxFile = kBgmPathMax;
    ofn.lpstrTitle = str::kEvaBgmTitle;
    ofn.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY |
                OFN_NOCHANGEDIR;
    if (GetOpenFileNameW(&ofn)) {
        StopBgmPreview();
        SetWindowTextW(GetDlgItem(hwnd_, IDC_EVA_BGM), file);
        UpdateBgmPlayButton();
    }
}

bool SettingsDialog::OnOk()
{
    const int startMin = GetDtpMinutes(GetDlgItem(hwnd_, IDC_START));
    const int endMin = GetDtpMinutes(GetDlgItem(hwnd_, IDC_END));
    const int durationMin = GetDtpMinutes(GetDlgItem(hwnd_, IDC_DURATION));
    if (startMin < 0 || endMin < 0 || durationMin < 0)
        return false;
    if (startMin >= endMin) {
        MessageBoxW(hwnd_, str::kInvalidRange, str::kAppName, MB_OK | MB_ICONWARNING);
        return false;
    }

    const bool wantAutorun =
        Button_GetCheck(GetDlgItem(hwnd_, IDC_AUTORUN)) == BST_CHECKED;
    if (wantAutorun != App::AutorunEnabled()) {
        if (!App::SetAutorun(wantAutorun)) {
            MessageBoxW(hwnd_, str::kRegistryError, str::kAppName, MB_OK | MB_ICONWARNING);
            return false;
        }
    }

    wchar_t msg[App::kMaxMessageLen];
    GetWindowTextW(GetDlgItem(hwnd_, IDC_MESSAGE), msg, (int)App::kMaxMessageLen);

    int evaMinutes = evaMinSel_;
    if (evaSel_ && !ParseEvaMinutes(hwnd_, evaMinutes)) {
        MessageBoxW(hwnd_, str::kInvalidEvaLead, str::kAppName, MB_OK | MB_ICONWARNING);
        return false;
    }
    evaMinSel_ = evaMinutes;

    GetWindowTextW(GetDlgItem(hwnd_, IDC_EVA_BGM), evaBgmSel_, (int)kBgmPathMax);
    evaBgmSel_[kBgmPathMax - 1] = L'\0';
    TrimInPlace(evaBgmSel_);
    if (evaSel_ && evaBgmSel_[0] != L'\0') {
        StopBgmPreview();
        if (!BgmPlayer::TestPlayable(evaBgmSel_)) {
            MessageBoxW(hwnd_, str::kEvaBgmError, str::kAppName, MB_OK | MB_ICONWARNING);
            return false;
        }
    }

    app_->ApplySettings(startMin, endMin, durationMin, msg);
    app_->ApplyCountdownBackground(bgSel_, bgColorSel_);
    app_->ApplyEvaSettings(evaSel_, evaMinSel_, evaBgmSel_, evaBgmLoopSel_);
    Finish(1);
    return true;
}

void SettingsDialog::OnReset()
{
    if (MessageBoxW(hwnd_, str::kResetConfirm, str::kAppName,
                    MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
        return;
    if (!app_->ResetAll()) {
        MessageBoxW(hwnd_, str::kRegistryError, str::kAppName, MB_OK | MB_ICONWARNING);
        return;
    }
    // Restore the dialog controls to the default values.
    SetDtpTime(GetDlgItem(hwnd_, IDC_START), App::kDefaultStartMin);
    SetDtpTime(GetDlgItem(hwnd_, IDC_END), App::kDefaultEndMin);
    SetDtpTime(GetDlgItem(hwnd_, IDC_DURATION), App::kDefaultDurationMin);
    Button_SetCheck(GetDlgItem(hwnd_, IDC_AUTORUN), App::AutorunEnabled() ? BST_CHECKED
                                                                          : BST_UNCHECKED);
    bgSel_ = false; // ResetAll restored the defaults (plate off, default color)
    bgColorSel_ = CountdownWindow::kDefaultBgColor;
    Button_SetCheck(GetDlgItem(hwnd_, IDC_BG_ENABLED), BST_UNCHECKED);
    UpdateBgControls();
    InvalidateRect(GetDlgItem(hwnd_, IDC_BG_COLOR), nullptr, TRUE);
    evaSel_ = false;
    evaMinSel_ = App::kDefaultEvaLeadMin;
    evaBgmSel_[0] = L'\0';
    evaBgmLoopSel_ = true;
    StopBgmPreview();
    bgmPreview_.SetLoop(evaBgmLoopSel_);
    Button_SetCheck(GetDlgItem(hwnd_, IDC_EVA_ENABLED), BST_UNCHECKED);
    SetEvaMinutesText(evaMinSel_);
    SetWindowTextW(GetDlgItem(hwnd_, IDC_EVA_BGM), L"");
    Button_SetCheck(GetDlgItem(hwnd_, IDC_EVA_BGM_LOOP), BST_CHECKED);
    UpdateEvaControls();
    SetMessageText(app_->Message()); // ResetAll restored the default message
    RefreshInfo();
}

void SettingsDialog::Finish(INT_PTR result)
{
    result_ = result;
    StopBgmPreview();
    if (hwnd_ && IsWindow(hwnd_)) {
        KillTimer(hwnd_, IDT_DLG);
        DestroyWindow(hwnd_);
    }
}

LRESULT CALLBACK SettingsDialog::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    auto* self = reinterpret_cast<SettingsDialog*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        self = static_cast<SettingsDialog*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    if (self)
        return self->HandleMessage(hwnd, msg, wp, lp);
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT SettingsDialog::HandleMessage(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDC_OK:
            OnOk();
            return 0;
        case IDC_CANCEL:
            Finish(0);
            return 0;
        case IDC_RESET:
            OnReset();
            return 0;
        case IDC_BG_ENABLED:
            if (HIWORD(wp) == BN_CLICKED) {
                // BS_AUTOCHECKBOX has already toggled; just mirror the state.
                bgSel_ = Button_GetCheck(reinterpret_cast<HWND>(lp)) == BST_CHECKED;
                UpdateBgControls();
            }
            return 0;
        case IDC_BG_COLOR:
            if (HIWORD(wp) == BN_CLICKED)
                ChooseBgColor();
            return 0;
        case IDC_EVA_ENABLED:
            if (HIWORD(wp) == BN_CLICKED) {
                evaSel_ = Button_GetCheck(reinterpret_cast<HWND>(lp)) == BST_CHECKED;
                if (!evaSel_)
                    StopBgmPreview();
                UpdateEvaControls();
            }
            return 0;
        case IDC_EVA_BGM:
            if (HIWORD(wp) == EN_CHANGE) {
                if (bgmPreviewPlaying_)
                    StopBgmPreview();
                UpdateBgmPlayButton();
            }
            return 0;
        case IDC_EVA_BGM_BROWSE:
            if (HIWORD(wp) == BN_CLICKED)
                BrowseBgm();
            return 0;
        case IDC_EVA_BGM_PLAY:
            if (HIWORD(wp) == BN_CLICKED)
                ToggleBgmPreview();
            return 0;
        case IDC_EVA_BGM_LOOP:
            if (HIWORD(wp) == BN_CLICKED) {
                evaBgmLoopSel_ = Button_GetCheck(reinterpret_cast<HWND>(lp)) == BST_CHECKED;
                bgmPreview_.SetLoop(evaBgmLoopSel_);
            }
            return 0;
        }
        break;
    case WM_DRAWITEM:
        if (wp == IDC_BG_COLOR) {
            auto* dis = reinterpret_cast<DRAWITEMSTRUCT*>(lp);
            HBRUSH fill = CreateSolidBrush(bgColorSel_);
            FillRect(dis->hDC, &dis->rcItem, fill);
            DeleteObject(fill);
            FrameRect(dis->hDC, &dis->rcItem,
                      static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
            if (dis->itemState & ODS_FOCUS)
                DrawFocusRect(dis->hDC, &dis->rcItem);
            return TRUE;
        }
        break;
    case WM_TIMER:
        if (wp == IDT_DLG) {
            RefreshInfo();
            if (bgmPreviewPlaying_) {
                bgmPreview_.Poll(); // loop preview playback when track ends
                if (!bgmPreview_.IsActive()) {
                    // Single-shot playback finished: reset the button.
                    bgmPreviewPlaying_ = false;
                    UpdateBgmPlayButton();
                }
            }
        }
        return 0;
    case WM_CLOSE:
        Finish(0);
        return 0;
    case WM_DESTROY:
        s_openDialog = nullptr;
        hwnd_ = nullptr;
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}
