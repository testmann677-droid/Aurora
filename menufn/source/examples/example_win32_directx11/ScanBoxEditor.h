#pragma once

#include <windows.h>

namespace pm {

// A temporary topmost window that draws the scan box on the real monitor and
// lets the user move it or resize it symmetrically around its centre. The
// window only exists while editing; normal display stays click-through.
class ScanBoxEditor {
public:
    bool Begin(const RECT& box, const RECT& monitor);
    void SetAccentColor(COLORREF color);
    void Poll();                  // processes mouse drag
    bool Active() const { return active_; }
    RECT Box() const { return box_; }
    void End();

private:
    static LRESULT CALLBACK WndProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT Handle(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
    void ApplyRect();
    void Paint();

    HWND window_ = nullptr;
    RECT box_{};
    RECT monitor_{};
    RECT startBox_{};
    POINT startMouse_{};
    int dragMode_ = 0; // 0 none, 1 move, 2 left/right, 3 top/bottom, 4 corner
    bool active_ = false;
    HBRUSH keyBrush_ = nullptr;
    HPEN borderPen_ = nullptr;
    HPEN handlePen_ = nullptr;
    COLORREF accentColor_ = RGB(255, 255, 255);
};

} // namespace pm
