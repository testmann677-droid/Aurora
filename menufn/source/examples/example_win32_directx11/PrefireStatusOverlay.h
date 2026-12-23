#pragma once

#include <windows.h>

namespace pm {

class PrefireStatusOverlay {
public:
    bool Initialize(HINSTANCE instance);
    void Shutdown();
    void SetVisible(bool visible);
    void SetLocked(bool locked);
    void SetStatus(const wchar_t* text, COLORREF accent);
    void SetPosition(int x, int y);
    POINT Position() const;
    bool ConsumeMoved();

private:
    static LRESULT CALLBACK WndProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT Handle(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
    void Reposition();

    HWND window_ = nullptr;
    bool visible_ = false;
    bool locked_ = true;
    bool dragging_ = false;
    bool moved_ = false;
    POINT dragStart_{};
    RECT dragRect_{};
    wchar_t text_[64] = L"Off";
    COLORREF accent_ = RGB(120, 190, 140);
    HFONT font_ = nullptr;
};

} // namespace pm
