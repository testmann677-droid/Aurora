#include "ScanBoxOverlay.h"

#include <algorithm>

namespace pm {
namespace {

constexpr int kThickness = 2;

const wchar_t* ClassName() { return L"PixelMacroScanBoxEdge"; }

} // namespace

LRESULT CALLBACK ScanBoxOverlay::WndProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        return TRUE;
    }
    if (message == WM_NCHITTEST) return HTTRANSPARENT;
    auto* self = reinterpret_cast<ScanBoxOverlay*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (self && (message == WM_ERASEBKGND || message == WM_PAINT)) {
        HDC dc = nullptr;
        PAINTSTRUCT ps{};
        if (message == WM_PAINT) {
            dc = BeginPaint(window, &ps);
        } else {
            dc = reinterpret_cast<HDC>(wParam);
        }
        if (dc) {
            RECT client{};
            GetClientRect(window, &client);
            HBRUSH brush = CreateSolidBrush(self->color_);
            FillRect(dc, &client, brush);
            DeleteObject(brush);
        }
        if (message == WM_PAINT)
            EndPaint(window, &ps);
        return message == WM_PAINT ? 0 : 1;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

bool ScanBoxOverlay::Initialize(HINSTANCE instance) {
    if (initialized_) return true;

    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = &ScanBoxOverlay::WndProc;
    windowClass.hInstance = instance;
    // Paint each strip with the live accent so the marker always matches the
    // theme and can still never be sampled as a target colour.
    windowClass.hbrBackground = nullptr;
    windowClass.lpszClassName = ClassName();
    if (!RegisterClassExW(&windowClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;

    const DWORD exStyle = WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT;
    for (HWND& strip : strips_) {
        strip = CreateWindowExW(exStyle, ClassName(), L"", WS_POPUP, 0, 0, kThickness, kThickness,
                                nullptr, nullptr, instance, this);
        if (!strip) return false;
    }

    initialized_ = true;
    return true;
}

void ScanBoxOverlay::SetColor(COLORREF color) {
    if (color == color_) return;
    color_ = color;
    for (HWND strip : strips_) {
        if (!strip) continue;
        InvalidateRect(strip, nullptr, TRUE);
        if (visible_) UpdateWindow(strip);
    }
}

void ScanBoxOverlay::PlaceStrip(int index, int x, int y, int width, int height) {
    if (!strips_[index]) return;
    SetWindowPos(strips_[index], HWND_TOPMOST, x, y, std::max(1, width), std::max(1, height),
                 SWP_NOACTIVATE | (visible_ ? SWP_SHOWWINDOW : SWP_NOZORDER));
    if (!visible_) ShowWindow(strips_[index], SW_HIDE);
}

void ScanBoxOverlay::Update(const RECT& box) {
    if (!initialized_) return;
    if (box.left == box_.left && box.top == box_.top && box.right == box_.right &&
        box.bottom == box_.bottom && visible_)
        return;

    box_ = box;
    const int x = static_cast<int>(box.left);
    const int y = static_cast<int>(box.top);
    const int w = std::max(1, static_cast<int>(box.right - box.left));
    const int h = std::max(1, static_cast<int>(box.bottom - box.top));

    PlaceStrip(0, x - kThickness, y - kThickness, w + kThickness * 2, kThickness); // top
    PlaceStrip(1, x - kThickness, y + h, w + kThickness * 2, kThickness);          // bottom
    PlaceStrip(2, x - kThickness, y, kThickness, h);                               // left
    PlaceStrip(3, x + w, y, kThickness, h);                                        // right
}

void ScanBoxOverlay::SetVisible(bool visible) {
    if (!initialized_) return;
    visible_ = visible;
    for (HWND strip : strips_) {
        if (!strip) continue;
        if (visible) {
            SetWindowPos(strip, HWND_TOPMOST, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
            InvalidateRect(strip, nullptr, TRUE);
        } else {
            ShowWindow(strip, SW_HIDE);
        }
    }
    if (visible) Update(box_);
}

void ScanBoxOverlay::Shutdown() {
    for (HWND& strip : strips_) {
        if (strip) {
            DestroyWindow(strip);
            strip = nullptr;
        }
    }
    initialized_ = false;
    visible_ = false;
}

} // namespace pm
