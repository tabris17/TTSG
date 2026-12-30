// EVA-style countdown panel (inspired by the eva-timer project).
// Shown N minutes before the deadline: pops up large and flat ("front view"),
// topmost and centered, then after 2 seconds shrinks into a compact tilted
// ("3D perspective") widget pinned to the top-right corner of the desktop.
// Stays topmost until the deadline (or right-click).
#pragma once
#include <windows.h>

#include "bgm.h"

class EvaCountdownWindow {
public:
    void Init(HINSTANCE inst);

    // Optional background music played while the panel is shown.
    // Empty path disables playback.
    void SetBgmPath(const wchar_t* path) { bgm_.SetPath(path); }
    void SetBgmLoop(bool loop) { bgm_.SetLoop(loop); }

    // Show the EVA countdown for the given deadline (local FILETIME, same
    // convention as App::goodbyeFT_). Replaces any window already shown.
    void Show(const FILETIME& deadlineFT);
    void Hide();
    bool IsShown() const { return hwnd_ && IsWindow(hwnd_) && IsWindowVisible(hwnd_); }

private:
    enum class Phase { Hidden, Big, Shrinking, Mini };

    static LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
    LRESULT HandleMessage(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

    void Paint(HDC dc, int cw, int ch);
    void DrawFlat(HDC dc, int cw, int ch);
    bool RenderTilted(HDC dc, int cw, int ch, double tilt);
    void StartShrink();
    void Animate();
    void Relayout();
    void ComputeBigRect(RECT& out) const;
    void ComputeMiniRect(RECT& out) const;
    long long RemainingCentis() const;

    HINSTANCE inst_ = nullptr;
    HWND hwnd_ = nullptr;
    bool classRegistered_ = false;
    Phase phase_ = Phase::Hidden;
    FILETIME deadlineFT_{};

    // Shrink animation state
    RECT animFrom_{};
    RECT animTo_{};
    ULONGLONG animStart_ = 0;
    // Perspective tilt: 0 = flat front view (big popup), 1 = CSS-tilted view
    // (mini widget; ramps up during the shrink animation).
    double tilt_ = 0.0;

    int tickCount_ = 0; // counts IDT_EVA_TICK ticks for periodic topmost reassert

    BgmPlayer bgm_;
};
