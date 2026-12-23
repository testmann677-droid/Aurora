#include "PrefireStatusOverlay.h"

#include <algorithm>
#include <windowsx.h>

namespace pm {
namespace {

const wchar_t* ClassName() { return L"PixelMacroPrefireStatus"; }

} // namespace

bool PrefireStatusOverlay::Initialize(HINSTANCE instance) {
    if (window_)
        return true;
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = &PrefireStatusOverlay::WndProc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr, IDC_SIZEALL);
    wc.lpszClassName = ClassName();
    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return false;
    font_ = CreateFontW(-15, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    window_ = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT,
        ClassName(), L"", WS_POPUP, 40, 140, 190, 46, nullptr, nullptr, instance, this);
    if (!window_)
        return false;
    moved_ = false;
    return true;
}

void PrefireStatusOverlay::Shutdown() {
    if (window_) {
        DestroyWindow(window_);
        window_ = nullptr;
    }
    if (font_) {
        DeleteObject(font_);
        font_ = nullptr;
    }
}

void PrefireStatusOverlay::Reposition() {
    if (!window_)
        return;
    RECT rect{};
    GetWindowRect(window_, &rect);
    SetWindowPos(window_, HWND_TOPMOST, rect.left, rect.top, 190, 46, SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

void PrefireStatusOverlay::SetVisible(bool visible) {
    if (!window_)
        return;
    visible_ = visible;
    ShowWindow(window_, visible ? SW_SHOWNOACTIVATE : SW_HIDE);
    if (visible)
        Reposition();
}

void PrefireStatusOverlay::SetLocked(bool locked) {
    if (!window_)
        return;
    locked_ = locked;
    LONG_PTR ex = GetWindowLongPtrW(window_, GWL_EXSTYLE);
    if (locked)
        ex |= WS_EX_TRANSPARENT;
    else
        ex &= ~WS_EX_TRANSPARENT;
    SetWindowLongPtrW(window_, GWL_EXSTYLE, ex);
}

void PrefireStatusOverlay::SetStatus(const wchar_t* text, COLORREF accent) {
    if (!text)
        return;
    if (accent_ == accent && lstrcmpW(text_, text) == 0)
        return;
    wcsncpy_s(text_, text, _TRUNCATE);
    accent_ = accent;
    if (window_ && visible_)
        InvalidateRect(window_, nullptr, FALSE);
}

void PrefireStatusOverlay::SetPosition(int x, int y) {
    if (!window_)
        return;
    SetWindowPos(window_, HWND_TOPMOST, x, y, 190, 46, SWP_NOACTIVATE);
}

POINT PrefireStatusOverlay::Position() const {
    POINT point{ 40, 140 };
    if (window_) {
        RECT rect{};
        GetWindowRect(window_, &rect);
        point.x = rect.left;
        point.y = rect.top;
    }
    return point;
}

bool PrefireStatusOverlay::ConsumeMoved() {
    const bool moved = moved_;
    moved_ = false;
    return moved;
}

LRESULT CALLBACK PrefireStatusOverlay::WndProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    PrefireStatusOverlay* self = reinterpret_cast<PrefireStatusOverlay*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = reinterpret_cast<PrefireStatusOverlay*>(cs->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    if (self)
        return self->Handle(window, message, wParam, lParam);
    return DefWindowProcW(window, message, wParam, lParam);
}

LRESULT PrefireStatusOverlay::Handle(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(window, &ps);
        RECT client{};
        GetClientRect(window, &client);
        HBRUSH background = CreateSolidBrush(RGB(12, 12, 12));
        FillRect(dc, &client, background);
        DeleteObject(background);
        HBRUSH border = CreateSolidBrush(accent_);
        FrameRect(dc, &client, border);
        DeleteObject(border);
        HBRUSH dot = CreateSolidBrush(accent_);
        const int radius = 4;
        Ellipse(dc, 14 - radius, 23 - radius, 14 + radius, 23 + radius);
        DeleteObject(dot);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(238, 238, 238));
        HGDIOBJ oldFont = SelectObject(dc, font_);
        RECT textRect{ 28, 0, client.right - 10, client.bottom };
        DrawTextW(dc, text_, -1, &textRect, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        SelectObject(dc, oldFont);
        EndPaint(window, &ps);
        return 0;
    }
    case WM_LBUTTONDOWN:
        if (!locked_) {
            dragging_ = true;
            POINT mouse{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            ClientToScreen(window, &mouse);
            GetWindowRect(window, &dragRect_);
            dragStart_ = mouse;
            SetCapture(window);
        }
        return 0;
    case WM_MOUSEMOVE:
        if (dragging_) {
            POINT mouse{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            ClientToScreen(window, &mouse);
            const int x = dragRect_.left + (mouse.x - dragStart_.x);
            const int y = dragRect_.top + (mouse.y - dragStart_.y);
            SetWindowPos(window, HWND_TOPMOST, x, y, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
        }
        return 0;
    case WM_LBUTTONUP:
        if (dragging_) {
            dragging_ = false;
            moved_ = true;
            if (GetCapture() == window)
                ReleaseCapture();
        }
        return 0;
    case WM_CAPTURECHANGED:
        dragging_ = false;
        return 0;
    case WM_DESTROY:
        if (window_ == window)
            window_ = nullptr;
        return 0;
    default:
        break;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

} // namespace pm
