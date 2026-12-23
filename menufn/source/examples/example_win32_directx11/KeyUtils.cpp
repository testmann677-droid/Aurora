#include "KeyUtils.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <iterator>
#include <mutex>
#include <vector>
#include <array>

namespace pm {
namespace {

std::atomic<int> g_inputFailures{ 0 };
HANDLE g_inputActivity = nullptr;

std::mutex g_traceMutex;
// Keyboard downs store the virtual key (1..255). Mouse downs store
// -(button + 1) so the two never mix.
std::vector<int> g_outputTrace;

int VirtualKeyFromInput(const INPUT& input) {
    if (input.type != INPUT_KEYBOARD)
        return 0;
    if ((input.ki.dwFlags & KEYEVENTF_KEYUP) != 0)
        return 0;
    if (input.ki.wVk != 0)
        return static_cast<int>(input.ki.wVk);
    if (input.ki.wScan != 0) {
        UINT scan = input.ki.wScan;
        if ((input.ki.dwFlags & KEYEVENTF_EXTENDEDKEY) != 0)
            scan |= 0xE000u;
        const UINT vk = ::MapVirtualKeyW(scan, MAPVK_VSC_TO_VK_EX);
        return static_cast<int>(vk);
    }
    return 0;
}

int MouseButtonFromFlags(DWORD flags) {
    if ((flags & MOUSEEVENTF_LEFTDOWN) != 0) return 0;
    if ((flags & MOUSEEVENTF_RIGHTDOWN) != 0) return 1;
    if ((flags & MOUSEEVENTF_MIDDLEDOWN) != 0) return 2;
    if ((flags & MOUSEEVENTF_XDOWN) != 0) return 3;
    return -1;
}

void TraceInputs(const INPUT* inputs, UINT count) {
    if (!inputs || count == 0)
        return;
    std::lock_guard<std::mutex> lock(g_traceMutex);
    for (UINT i = 0; i < count; ++i) {
        const INPUT& input = inputs[i];
        int entry = 0;
        if (input.type == INPUT_KEYBOARD) {
            entry = VirtualKeyFromInput(input);
        } else if (input.type == INPUT_MOUSE) {
            const int button = MouseButtonFromFlags(input.mi.dwFlags);
            if (button >= 0)
                entry = -(button + 1);
        }
        if (entry != 0 && g_outputTrace.size() < 512)
            g_outputTrace.push_back(entry);
    }
}

} // namespace

namespace {

// One central sender and held-key ledger for every Aurora macro engine.
// All SendInput calls pass through one mutex so a release from one thread can
// never be inserted before a press from another thread.
std::mutex g_centralSendMutex;
bool g_heldKeyboard[256] = {};
bool g_heldMouse[8] = {}; // left, right, middle, x1, x2, wheel

int MouseSlotFromFlags(DWORD flags) {
    if (flags & MOUSEEVENTF_LEFTDOWN) return 0;
    if (flags & MOUSEEVENTF_LEFTUP) return 0;
    if (flags & MOUSEEVENTF_RIGHTDOWN) return 1;
    if (flags & MOUSEEVENTF_RIGHTUP) return 1;
    if (flags & MOUSEEVENTF_MIDDLEDOWN) return 2;
    if (flags & MOUSEEVENTF_MIDDLEUP) return 2;
    if (flags & MOUSEEVENTF_XDOWN) return 3;
    if (flags & MOUSEEVENTF_XUP) return 3;
    return -1;
}

void TrackInputsLocked(const INPUT* inputs, UINT count) {
    for (UINT i = 0; i < count; ++i) {
        const INPUT& input = inputs[i];
        if (input.type == INPUT_KEYBOARD) {
            const int vk = VirtualKeyFromInput(input);
            int key = vk;
            if (key == 0 && input.ki.wVk != 0) key = input.ki.wVk;
            if (key > 0 && key < 256) {
                const bool up = (input.ki.dwFlags & KEYEVENTF_KEYUP) != 0;
                g_heldKeyboard[key] = !up;
            }
        } else if (input.type == INPUT_MOUSE) {
            if (input.mi.dwFlags & MOUSEEVENTF_WHEEL) continue;
            int slot = MouseSlotFromFlags(input.mi.dwFlags);
            if (slot >= 0 && slot < 8) {
                if (input.mi.dwFlags & MOUSEEVENTF_XDOWN) {
                    if (input.mi.mouseData == XBUTTON2) slot = 4;
                } else if (input.mi.dwFlags & MOUSEEVENTF_XUP) {
                    if (input.mi.mouseData == XBUTTON2) slot = 4;
                }
                const bool up = (input.mi.dwFlags & (MOUSEEVENTF_LEFTUP | MOUSEEVENTF_RIGHTUP
                    | MOUSEEVENTF_MIDDLEUP | MOUSEEVENTF_XUP)) != 0;
                g_heldMouse[slot] = !up;
            }
        }
    }
}

} // namespace

bool SendInputChecked(const INPUT* inputs, UINT count) {
    std::lock_guard<std::mutex> lock(g_centralSendMutex);
    const UINT inserted = ::SendInput(count, const_cast<INPUT*>(inputs), sizeof(INPUT));
    if (inserted != count) {
        g_inputFailures.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
    TrackInputsLocked(inputs, count);
    TraceInputs(inputs, count);
    return true;
}

int ReleaseAllHeldInputs() {
    std::lock_guard<std::mutex> lock(g_centralSendMutex);
    std::vector<INPUT> ups;
    ups.reserve(16);
    for (int vk = 1; vk < 256; ++vk) {
        if (!g_heldKeyboard[vk]) continue;
        g_heldKeyboard[vk] = false;
        INPUT input{};
        input.type = INPUT_KEYBOARD;
        const UINT scan = VirtualKeyScanCode(static_cast<UINT>(vk));
        if (scan != 0) {
            input.ki.wScan = static_cast<WORD>(scan & 0xFFu);
            input.ki.dwFlags = KEYEVENTF_SCANCODE | KEYEVENTF_KEYUP;
            if (scan & 0xE000u) input.ki.dwFlags |= KEYEVENTF_EXTENDEDKEY;
        } else {
            input.ki.wVk = static_cast<WORD>(vk);
            input.ki.dwFlags = KEYEVENTF_KEYUP;
        }
        ups.push_back(input);
    }
    auto addMouseUp = [&](DWORD flags, DWORD data) {
        INPUT input{};
        input.type = INPUT_MOUSE;
        input.mi.dwFlags = flags;
        input.mi.mouseData = data;
        ups.push_back(input);
    };
    if (g_heldMouse[0]) { g_heldMouse[0] = false; addMouseUp(MOUSEEVENTF_LEFTUP, 0); }
    if (g_heldMouse[1]) { g_heldMouse[1] = false; addMouseUp(MOUSEEVENTF_RIGHTUP, 0); }
    if (g_heldMouse[2]) { g_heldMouse[2] = false; addMouseUp(MOUSEEVENTF_MIDDLEUP, 0); }
    if (g_heldMouse[3]) { g_heldMouse[3] = false; addMouseUp(MOUSEEVENTF_XUP, XBUTTON1); }
    if (g_heldMouse[4]) { g_heldMouse[4] = false; addMouseUp(MOUSEEVENTF_XUP, XBUTTON2); }
    if (!ups.empty())
        ::SendInput(static_cast<UINT>(ups.size()), ups.data(), sizeof(INPUT));
    return static_cast<int>(ups.size());
}

void OutputTraceReset() {
    std::lock_guard<std::mutex> lock(g_traceMutex);
    g_outputTrace.clear();
}

int OutputTraceCount() {
    std::lock_guard<std::mutex> lock(g_traceMutex);
    return static_cast<int>(g_outputTrace.size());
}

bool OutputTraceHasKey(int virtualKey) {
    return OutputTraceIndexOfKey(virtualKey) >= 0;
}

int OutputTraceIndexOfKey(int virtualKey) {
    return OutputTraceIndexOfKeyAfter(virtualKey, -1);
}

int OutputTraceIndexOfKeyAfter(int virtualKey, int afterIndex) {
    std::lock_guard<std::mutex> lock(g_traceMutex);
    for (int i = afterIndex + 1; i < static_cast<int>(g_outputTrace.size()); ++i) {
        if (g_outputTrace[static_cast<size_t>(i)] == virtualKey)
            return i;
    }
    return -1;
}

bool OutputTraceHasMouseButton(int button) {
    std::lock_guard<std::mutex> lock(g_traceMutex);
    const int entry = -(button + 1);
    return std::find(g_outputTrace.begin(), g_outputTrace.end(), entry) != g_outputTrace.end();
}

int InputFailureCount() {
    return g_inputFailures.load(std::memory_order_relaxed);
}

HANDLE InputActivityEvent() {
    if (!g_inputActivity)
        g_inputActivity = ::CreateEventW(nullptr, FALSE, FALSE, nullptr);
    return g_inputActivity;
}

void SignalInputActivity() {
    HANDLE event = InputActivityEvent();
    if (event)
        ::SetEvent(event);
}

namespace {

std::string Narrow(const wchar_t* text) {
    if (!text || !*text) return {};
    const int size = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
    if (size <= 1) return {};
    std::string out(static_cast<size_t>(size - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text, -1, out.data(), size, nullptr, nullptr);
    return out;
}

} // namespace

UINT VirtualKeyScanCode(UINT vk) {
    switch (vk) {
    case VK_LSHIFT: return 0x2A;
    case VK_RSHIFT: return 0x36;
    case VK_LCONTROL: return 0x1D;
    case VK_RCONTROL: return 0xE01D;
    case VK_LMENU: return 0x38;
    case VK_RMENU: return 0xE038;
    default: return MapVirtualKeyW(vk, MAPVK_VK_TO_VSC_EX);
    }
}

bool IsBindableTriggerKey(UINT virtualKey) {
    // Mouse 4/5 can be held while a normal click happens, so they work well.
    if (virtualKey == VK_XBUTTON1 || virtualKey == VK_XBUTTON2) return true;
    if (virtualKey < 0x07 || virtualKey > 0xFE) return false;
    switch (virtualKey) {
    case VK_CANCEL:
    case VK_PACKET:
    case VK_PROCESSKEY:
    case VK_ATTN:
        return false;
    default:
        return true;
    }
}

bool IsTriggerKeyDown(UINT virtualKey) {
    if (!IsBindableTriggerKey(virtualKey)) return false;
    return (GetAsyncKeyState(static_cast<int>(virtualKey)) & 0x8000) != 0;
}

std::string VirtualKeyName(UINT virtualKey) {
    if (virtualKey == 0) return "Not set";
    if (virtualKey == VK_XBUTTON1) return "Mouse 4";
    if (virtualKey == VK_XBUTTON2) return "Mouse 5";

    // GetKeyNameText reports the localized label, which on several layouts is
    // just "Shift"/"Alt" for both sides. Keep the explicit side names so the
    // two trigger rows can never be confused for one another.
    switch (virtualKey) {
    case VK_LSHIFT: return "Left Shift";
    case VK_RSHIFT: return "Right Shift";
    case VK_LCONTROL: return "Left Ctrl";
    case VK_RCONTROL: return "Right Ctrl";
    case VK_LMENU: return "Left Alt";
    case VK_RMENU: return "Right Alt";
    default: break;
    }

    wchar_t name[64]{};
    const UINT scan = VirtualKeyScanCode(virtualKey);
    LONG lparam = static_cast<LONG>((scan & 0xFFu) << 16);
    if (scan & 0xE000u) lparam |= 1 << 24;
    if (scan != 0 && GetKeyNameTextW(lparam, name, static_cast<int>(std::size(name))) > 0) {
        const std::string text = Narrow(name);
        if (!text.empty()) return text;
    }

    char fallback[32]{};
    std::snprintf(fallback, sizeof(fallback), "Key 0x%02X", virtualKey);
    return fallback;
}

void KeyRecorder::Begin(HWND owner) {
    owner_ = owner;
    active_ = true;
    unbindPending_ = false;
    unbind_ = false;
    std::fill(std::begin(down_), std::end(down_), false);
    for (int vk = 0; vk < 256; ++vk) {
        down_[vk] = (GetAsyncKeyState(vk) & 0x8000) != 0;
    }
}

void KeyRecorder::Cancel() {
    active_ = false;
    owner_ = nullptr;
}

UINT KeyRecorder::Poll() {
    if (!active_) return 0;
    if (owner_ && GetForegroundWindow() != owner_) return 0;

    if ((GetAsyncKeyState(VK_ESCAPE) & 0x8000) && !down_[VK_ESCAPE]) {
        const unsigned long long now = GetTickCount64();
        if (unbindPending_ && now <= escapeDeadline_) {
            Cancel();
            unbind_ = true;
            unbindPending_ = false;
            return 0;
        }
        unbindPending_ = true;
        escapeDeadline_ = now + 500ull;
        down_[VK_ESCAPE] = true;
        return 0;
    }

    UINT captured = 0;
    for (int vk = 1; vk < 256; ++vk) {
        const bool isDown = (GetAsyncKeyState(vk) & 0x8000) != 0;
        if (isDown && !down_[vk] && IsBindableTriggerKey(static_cast<UINT>(vk))) {
            captured = static_cast<UINT>(vk);
        }
        down_[vk] = isDown;
    }

    if (captured != 0) Cancel();
    return captured;
}

} // namespace pm
