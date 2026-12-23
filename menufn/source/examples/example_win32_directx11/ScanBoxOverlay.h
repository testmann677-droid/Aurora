#pragma once

#include <windows.h>

namespace pm {

// Four thin, topmost, click-through windows that draw the scan rectangle just
// OUTSIDE the captured area so the border can never be sampled as a target
// colour. The border follows the live Aurora accent colour.
class ScanBoxOverlay {
public:
    bool Initialize(HINSTANCE instance);
    void Update(const RECT& box);
    void SetVisible(bool visible);
    void SetColor(COLORREF color);
    void Shutdown();

private:
    static LRESULT CALLBACK WndProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
    void PlaceStrip(int index, int x, int y, int width, int height);

    HWND strips_[4]{};
    RECT box_{};
    bool visible_ = false;
    bool initialized_ = false;
    COLORREF color_ = RGB(255, 255, 255);
};

} // namespace pm
