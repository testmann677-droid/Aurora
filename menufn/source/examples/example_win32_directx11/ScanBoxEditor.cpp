#include "ScanBoxEditor.h"

#include <algorithm>
#include <windowsx.h>

namespace pm {
namespace {

constexpr int kMargin = 18;
constexpr int kHandle = 9;
constexpr int kMinSize = 40;
const COLORREF kKeyColor = RGB(1, 2, 3);

const wchar_t* ClassName() { return L"PixelMacroScanBoxEditor"; }

} // namespace

bool ScanBoxEditor::Begin(const RECT& box, const RECT& monitor) {
    End();
    box_ = box;
    monitor_ = monitor;
    startBox_ = box;
    dragMode_ = 0;

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = &ScanBoxEditor::WndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_CROSS);
    wc.lpszClassName = ClassName();
    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return false;

    if (!keyBrush_) keyBrush_ = CreateSolidBrush(kKeyColor);
    if (!borderPen_) borderPen_ = CreatePen(PS_SOLID, 2, accentColor_);
    if (!handlePen_) handlePen_ = CreatePen(PS_SOLID, 1, RGB(245, 245, 247));

    const int width = (box.right - box.left) + kMargin * 2;
    const int height = (box.bottom - box.top) + kMargin * 2;
    window_ = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYERED,
        ClassName(), L"", WS_POPUP,
        box.left - kMargin, box.top - kMargin, std::max(80, width), std::max(80, height),
        nullptr, nullptr, wc.hInstance, this);
    if (!window_)
        return false;
    SetLayeredWindowAttributes(window_, kKeyColor, 255, LWA_COLORKEY);
    ShowWindow(window_, SW_SHOWNOACTIVATE);
    SetWindowPos(window_, HWND_TOPMOST, box.left - kMargin, box.top - kMargin,
        std::max(80, width), std::max(80, height), SWP_NOACTIVATE | SWP_SHOWWINDOW);
    active_ = true;
    return true;
}

void ScanBoxEditor::SetAccentColor(COLORREF color) {
    if (color == accentColor_ && borderPen_) return;
    accentColor_ = color;
    if (borderPen_) DeleteObject(borderPen_);
    borderPen_ = CreatePen(PS_SOLID, 2, accentColor_);
    if (window_) InvalidateRect(window_, nullptr, FALSE);
}

void ScanBoxEditor::End() {
    if (window_) {
        if (GetCapture() == window_)
            ReleaseCapture();
        DestroyWindow(window_);
        window_ = nullptr;
    }
    active_ = false;
    dragMode_ = 0;
}

void ScanBoxEditor::ApplyRect() {
    if (!window_)
        return;
    const int width = (box_.right - box_.left) + kMargin * 2;
    const int height = (box_.bottom - box_.top) + kMargin * 2;
    SetWindowPos(window_, HWND_TOPMOST, box_.left - kMargin, box_.top - kMargin,
        std::max(80, width), std::max(80, height), SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(window_, nullptr, FALSE);
}

void ScanBoxEditor::Poll() {
    if (!active_ || !window_ || dragMode_ == 0)
        return;
    POINT mouse{};
    GetCursorPos(&mouse);
    const int dx = mouse.x - startMouse_.x;
    const int dy = mouse.y - startMouse_.y;

    RECT next = startBox_;
    if (dragMode_ == 10) {
        next.left += dx;
        next.right += dx;
        next.top += dy;
        next.bottom += dy;
    } else {
        int horizontal = 0;
        int vertical = 0;
        if (dragMode_ == 2) horizontal = dx;
        else if (dragMode_ == 3) horizontal = -dx;
        else if (dragMode_ == 4) vertical = dy;
        else if (dragMode_ == 5) vertical = -dy;
        else if (dragMode_ == 6) { horizontal = dx; vertical = dy; }
        else if (dragMode_ == 7) { horizontal = -dx; vertical = dy; }
        else if (dragMode_ == 8) { horizontal = dx; vertical = -dy; }
        else if (dragMode_ == 9) { horizontal = -dx; vertical = -dy; }

        next.left = startBox_.left + horizontal;
        next.right = startBox_.right - horizontal;
        next.top = startBox_.top + vertical;
        next.bottom = startBox_.bottom - vertical;

        if (next.right - next.left < kMinSize) {
            const int center = (startBox_.left + startBox_.right) / 2;
            next.left = center - kMinSize / 2;
            next.right = next.left + kMinSize;
        }
        if (next.bottom - next.top < kMinSize) {
            const int center = (startBox_.top + startBox_.bottom) / 2;
            next.top = center - kMinSize / 2;
            next.bottom = next.top + kMinSize;
        }
    }

    const int width = next.right - next.left;
    const int height = next.bottom - next.top;
    if (next.left < monitor_.left) { next.left = monitor_.left; next.right = next.left + width; }
    if (next.right > monitor_.right) { next.right = monitor_.right; next.left = next.right - width; }
    if (next.top < monitor_.top) { next.top = monitor_.top; next.bottom = next.top + height; }
    if (next.bottom > monitor_.bottom) { next.bottom = monitor_.bottom; next.top = next.bottom - height; }

    if (next.left != box_.left || next.top != box_.top || next.right != box_.right || next.bottom != box_.bottom) {
        box_ = next;
        ApplyRect();
    }
}

void ScanBoxEditor::Paint() {
    if (!window_)
        return;
    PAINTSTRUCT ps{};
    HDC dc = BeginPaint(window_, &ps);
    RECT client{};
    GetClientRect(window_, &client);
    FillRect(dc, &client, keyBrush_);

    RECT border{ kMargin, kMargin, kMargin + (box_.right - box_.left), kMargin + (box_.bottom - box_.top) };
    HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
    HGDIOBJ oldPen = SelectObject(dc, borderPen_);
    Rectangle(dc, border.left, border.top, border.right, border.bottom);

    SelectObject(dc, handlePen_);
    SelectObject(dc, GetStockObject(WHITE_BRUSH));
    const POINT corners[4] = {
        {border.left, border.top}, {border.right, border.top},
        {border.left, border.bottom}, {border.right, border.bottom}
    };
    for (const POINT& p : corners)
        Rectangle(dc, p.x - kHandle / 2, p.y - kHandle / 2, p.x + kHandle / 2, p.y + kHandle / 2);

    SelectObject(dc, oldPen);
    SelectObject(dc, oldBrush);
    EndPaint(window_, &ps);
}

LRESULT CALLBACK ScanBoxEditor::WndProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    ScanBoxEditor* self = reinterpret_cast<ScanBoxEditor*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = reinterpret_cast<ScanBoxEditor*>(cs->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
#if defined(_WIN64)
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
#endif
    }
    if (self)
        return self->Handle(window, message, wParam, lParam);
    return DefWindowProcW(window, message, wParam, lParam);
}

LRESULT ScanBoxEditor::Handle(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case WM_PAINT:
        Paint();
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_LBUTTONDOWN: {
        POINT mouse{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        ClientToScreen(window, &mouse);
        const int left = box_.left;
        const int right = box_.right;
        const int top = box_.top;
        const int bottom = box_.bottom;
        const bool nearLeft = std::abs(mouse.x - left) <= kHandle;
        const bool nearRight = std::abs(mouse.x - right) <= kHandle;
        const bool nearTop = std::abs(mouse.y - top) <= kHandle;
        const bool nearBottom = std::abs(mouse.y - bottom) <= kHandle;
        if (nearLeft && nearTop) dragMode_ = 6;
        else if (nearRight && nearTop) dragMode_ = 7;
        else if (nearLeft && nearBottom) dragMode_ = 8;
        else if (nearRight && nearBottom) dragMode_ = 9;
        else if (nearLeft) dragMode_ = 2;
        else if (nearRight) dragMode_ = 3;
        else if (nearTop) dragMode_ = 4;
        else if (nearBottom) dragMode_ = 5;
        else if (mouse.x > left && mouse.x < right && mouse.y > top && mouse.y < bottom) dragMode_ = 10;
        else dragMode_ = 0;
        if (dragMode_ != 0) {
            startBox_ = box_;
            startMouse_ = mouse;
            SetCapture(window);
        }
        return 0;
    }
    case WM_MOUSEMOVE:
        Poll();
        return 0;
    case WM_LBUTTONUP:
        if (dragMode_ != 0) {
            dragMode_ = 0;
            if (GetCapture() == window)
                ReleaseCapture();
        }
        return 0;
    case WM_CAPTURECHANGED:
        dragMode_ = 0;
        return 0;
    case WM_DESTROY:
        if (GetCapture() == window)
            ReleaseCapture();
        if (window_ == window)
            window_ = nullptr;
        active_ = false;
        return 0;
    default:
        break;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

} // namespace pm
