#include "aurora_dragmacro.h"
#include "aurora_suspend.h"
#include "aurora_audio.h"
#include "KeyUtils.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <timeapi.h>
#include <vector>

namespace
{
    std::atomic<bool> g_enabled{ false };
    std::atomic<int> g_mode{ 1 };
    std::atomic<int> g_delayMs{ 5 };
    std::atomic<int> g_prefixDelayMs{ 2 };
    std::atomic<bool> g_editStyleMode{ false };
    std::atomic<bool> g_cycleEnabled{ false };
    std::atomic<int> g_cycleCount{ 2 };
    std::atomic<int> g_cycleModes[3] = { std::atomic<int>(2), std::atomic<int>(4), std::atomic<int>(1) };
    std::atomic<int> g_cycleIndex{ 0 };
    std::atomic<int> g_trigger{ 'F' };
    std::atomic<int> g_confirm{ 'P' };
    std::atomic<int> g_pickaxe{ 0 };
    std::atomic<int> g_shotgun{ 0 };
    std::atomic<int> g_sprint{ 0 };
    std::atomic<int> g_prefixSlot{ 0 };
    std::atomic<int> g_triggerSlot{ 0 };
    std::atomic<int> g_confirmSlot{ 0 };
    std::atomic<UINT> g_hotkeys[kAuroraDragHotkeyCount] = {
        VK_INSERT, VK_F4, VK_F2, VK_F3, 0, 0, 'I'
    };
    std::atomic<bool> g_stop{ false };
    std::atomic<bool> g_hookOk{ false };
    std::atomic<bool> g_pauseWhenMenuOpen{ true };
    std::atomic<bool> g_hotkeyCapture{ false };
    std::atomic<bool> g_triggerDown{ false };
    std::atomic<bool> g_confirmDown{ false };
    std::atomic<bool> g_keyboardHookOk{ false };
    std::atomic<bool> g_mouseHookOk{ false };
    std::atomic<unsigned long long> g_inputFailures{ 0 };
    std::atomic<unsigned long long> g_actionCount{ 0 };
    std::atomic<bool> g_inputErrorFlag{ false };
    std::mutex g_inputErrorMutex;
    std::string g_lastInputError;

    HWND g_window = nullptr;
    HHOOK g_keyboardHook = nullptr;
    HHOOK g_mouseHook = nullptr;
    std::thread g_hookThread;
    DWORD g_hookThreadId = 0;

    std::mutex g_startMutex;
    std::condition_variable g_startCv;
    bool g_hookReady = false;

    // The sequence runs from the hook callback itself. Only the optional
    // "Building Edit -> Select" delay needs another thread, and that thread is
    // a single high-resolution timer rather than a queue/worker round trip.
    std::mutex g_stateMutex;
    // Serializes the actual SendInput calls, so a key-up issued by one thread
    // can never be inserted ahead of the key-down issued by another. Lock order
    // is always g_stateMutex -> g_sendMutex, and the state lock is released
    // before SendInput so a hook callback is never blocked by a send.
    std::mutex g_sendMutex;
    std::condition_variable g_timerCv;
    std::thread g_timerThread;
    std::chrono::steady_clock::time_point g_selectDue;
    bool g_selectPending = false;
    // Pending confirm presses belong to one sequence; anything that cancels the
    // sequence invalidates the schedule.
    unsigned long long g_selectSequence = 0;
    bool g_selectHeld = false;
    bool g_triggerHeld = false;
    bool g_triggerSentDown = false;
    unsigned long long g_sequence = 0;

    std::atomic<bool> g_hotkeyHeld[256] = {};
    std::atomic<bool> g_editStyleToggleRequest{ false };

    UINT ScanCodeFor(UINT virtualKey)
    {
        switch (virtualKey)
        {
        case VK_LSHIFT: return 0x2A;
        case VK_RSHIFT: return 0x36;
        case VK_LCONTROL: return 0x1D;
        case VK_RCONTROL: return 0xE01D;
        case VK_LMENU: return 0x38;
        case VK_RMENU: return 0xE038;
        default: return ::MapVirtualKeyW(virtualKey, MAPVK_VK_TO_VSC_EX);
        }
    }

    void AppendKey(std::vector<INPUT>& out, UINT virtualKey, bool down)
    {
        INPUT input = {};
        input.type = INPUT_KEYBOARD;
        const UINT scan = ScanCodeFor(virtualKey);
        if (scan != 0)
        {
            input.ki.wScan = static_cast<WORD>(scan & 0xFFu);
            input.ki.dwFlags = KEYEVENTF_SCANCODE;
            if (scan & 0xE000u)
                input.ki.dwFlags |= KEYEVENTF_EXTENDEDKEY;
        }
        else
        {
            input.ki.wVk = static_cast<WORD>(virtualKey);
        }
        if (!down)
            input.ki.dwFlags |= KEYEVENTF_KEYUP;
        out.push_back(input);
    }

    void AppendMouse(std::vector<INPUT>& out, int code, bool down)
    {
        INPUT input = {};
        input.type = INPUT_MOUSE;
        switch (code)
        {
        case kAuroraDragMouseLeft:
            input.mi.dwFlags = down ? MOUSEEVENTF_LEFTDOWN : MOUSEEVENTF_LEFTUP;
            break;
        case kAuroraDragMouseRight:
            input.mi.dwFlags = down ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_RIGHTUP;
            break;
        case kAuroraDragMouseMiddle:
            input.mi.dwFlags = down ? MOUSEEVENTF_MIDDLEDOWN : MOUSEEVENTF_MIDDLEUP;
            break;
        case kAuroraDragMouse4:
        case kAuroraDragMouse5:
            input.mi.dwFlags = down ? MOUSEEVENTF_XDOWN : MOUSEEVENTF_XUP;
            input.mi.mouseData = code == kAuroraDragMouse4 ? XBUTTON1 : XBUTTON2;
            break;
        case kAuroraDragMouseWheelUp:
        case kAuroraDragMouseWheelDown:
            if (!down)
                return;
            input.mi.dwFlags = MOUSEEVENTF_WHEEL;
            input.mi.mouseData = code == kAuroraDragMouseWheelUp
                ? static_cast<DWORD>(WHEEL_DELTA) : static_cast<DWORD>(-WHEEL_DELTA);
            break;
        default:
            return;
        }
        out.push_back(input);
    }

    void AppendBind(std::vector<INPUT>& out, int code, bool down)
    {
        if (code >= kAuroraDragMouseFirst && code <= kAuroraDragMouseLast)
            AppendMouse(out, code, down);
        else if (code > 0)
            AppendKey(out, static_cast<UINT>(code), down);
    }

    void AppendTap(std::vector<INPUT>& out, int code)
    {
        AppendBind(out, code, true);
        AppendBind(out, code, false);
    }

    // SendInput returns how many events it inserted. Anything less means the
    // desktop dropped part of the sequence, so record it instead of ignoring it
    // and let the caller tell a full send from a partial one.
    UINT Flush(std::vector<INPUT>& batch, const char* stage)
    {
        if (batch.empty())
            return 0;

        const UINT count = static_cast<UINT>(batch.size());
        const bool ok = pm::SendInputChecked(batch.data(), count);
        batch.clear();
        if (ok)
        {
            g_actionCount.fetch_add(count, std::memory_order_relaxed);
            return count;
        }

        {
            std::lock_guard<std::mutex> lock(g_inputErrorMutex);
            g_lastInputError = std::string(stage) + ": SendInput was rejected for "
                + std::to_string(count) + " events (Windows error "
                + std::to_string(::GetLastError()) + "). The game window may be elevated.";
        }
        g_inputFailures.fetch_add(1, std::memory_order_relaxed);
        g_inputErrorFlag.store(true, std::memory_order_relaxed);
        return 0;
    }

    bool MenuVisible()
    {
        return g_window && ::IsWindowVisible(g_window) && !::IsIconic(g_window);
    }

    bool PauseActive()
    {
        return MenuVisible() && g_pauseWhenMenuOpen.load(std::memory_order_relaxed);
    }

    // Shared stage machine used by StartSequence, TimerThread and ReleaseAll.
    // stage 0 = idle, 1 = prefix -> Building Edit delay, 2 = Building Edit -> Select delay.
    int g_stage = 0;
    bool g_wheelMode = false;
    std::chrono::steady_clock::time_point g_stageDue;
    unsigned long long g_stageSequence = 0;

    void ReleaseSelectLocked(std::vector<INPUT>& batch)
    {
        if (g_selectHeld)
        {
            g_selectHeld = false;
            AppendBind(batch, g_confirm.load(std::memory_order_relaxed), false);
            g_confirmDown.store(false, std::memory_order_relaxed);
        }
        g_selectPending = false;
    }

    void CancelSequenceLocked(std::vector<INPUT>& batch)
    {
        ++g_sequence;
        g_stage = 0;
        g_triggerHeld = false;
        g_triggerDown.store(false, std::memory_order_relaxed);
        ReleaseSelectLocked(batch);
        if (g_triggerSentDown)
        {
            g_triggerSentDown = false;
            AppendBind(batch, g_trigger.load(std::memory_order_relaxed), false);
        }
    }

    void SendStageBatch(std::vector<INPUT>& batch)
    {
        if (!batch.empty())
            Flush(batch, "Drag Edit sequence");
    }

    // Begins the press sequence. Prefix modes tap their prefix first, wait the
    // prefix delay, press and hold Building Edit, wait the edit delay, then
    // press Select. Edit Style stops after Building Edit and never clicks Select.
    void StartSequence(int trigger, bool wheel)
    {
        std::vector<INPUT> batch;
        batch.reserve(8);
        {
            std::lock_guard<std::mutex> lock(g_stateMutex);
            if (g_triggerHeld)
                return;
            if (g_hotkeyCapture.load(std::memory_order_relaxed) || PauseActive() || !g_enabled.load(std::memory_order_relaxed))
                return;

            const int confirm = g_confirm.load(std::memory_order_relaxed);
            const bool editStyle = g_editStyleMode.load(std::memory_order_relaxed);
            if (trigger <= 0 || (!editStyle && confirm <= 0))
                return;

            const int mode = g_mode.load(std::memory_order_relaxed);
            const int prefix = mode == 2 ? g_pickaxe.load(std::memory_order_relaxed)
                : mode == 3 ? g_shotgun.load(std::memory_order_relaxed)
                : mode == 4 ? g_sprint.load(std::memory_order_relaxed) : 0;
            if (mode >= 2 && mode <= 4 && prefix <= 0)
                return;

            g_triggerHeld = true;
            g_triggerDown.store(!wheel, std::memory_order_relaxed);
            g_selectPending = false;
            g_selectHeld = false;
            g_triggerSentDown = false;
            const unsigned long long sequence = ++g_sequence;
            const int prefixDelay = std::max(0, g_prefixDelayMs.load(std::memory_order_relaxed));
            const int editDelay = std::max(0, g_delayMs.load(std::memory_order_relaxed));

            // Wheel triggers follow the same two delays as key triggers. They
            // are taps, so the timer releases them itself after the edit delay.
            bool triggerInBatch = false;
            if (wheel)
            {
                g_wheelMode = true;
                if (prefix > 0)
                    AppendTap(batch, prefix);
                g_stage = 1;
                g_stageDue = std::chrono::steady_clock::now() + std::chrono::milliseconds(prefix > 0 ? prefixDelay : 0);
                g_stageSequence = sequence;
                g_timerCv.notify_all();
            }
            else if (prefix > 0)
            {
                AppendTap(batch, prefix);
                g_stage = 1;
                g_stageDue = std::chrono::steady_clock::now() + std::chrono::milliseconds(prefixDelay);
                g_stageSequence = sequence;
                g_timerCv.notify_all();
            }
            else
            {
                AppendBind(batch, trigger, true);
                triggerInBatch = true;
                g_triggerSentDown = true;
                if (editStyle)
                {
                    g_stage = 0;
                }
                else if (editDelay <= 0)
                {
                    AppendBind(batch, confirm, true);
                    g_selectHeld = true;
                    g_confirmDown.store(true, std::memory_order_relaxed);
                    g_stage = 0;
                }
                else
                {
                    g_stage = 2;
                    g_stageDue = std::chrono::steady_clock::now() + std::chrono::milliseconds(editDelay);
                    g_stageSequence = sequence;
                    g_timerCv.notify_all();
                }
            }
            const UINT expected = static_cast<UINT>(batch.size());
            std::lock_guard<std::mutex> sendLock(g_sendMutex);
            const UINT sent = Flush(batch, "Drag Edit trigger");
            if (sent != expected)
            {
                // Roll back a partial send so no synthetic key stays held.
                ++g_sequence;
                g_stage = 0;
                g_triggerHeld = false;
                g_triggerDown.store(false, std::memory_order_relaxed);
                g_selectHeld = false;
                g_confirmDown.store(false, std::memory_order_relaxed);
                g_triggerSentDown = false;
                g_wheelMode = false;
                std::vector<INPUT> releaseBatch;
                if (prefix > 0 && sent > 0) AppendBind(releaseBatch, prefix, false);
                if (triggerInBatch && sent > 0) AppendBind(releaseBatch, trigger, false);
                if (!releaseBatch.empty()) Flush(releaseBatch, "Drag Edit partial release");
            }
        }
    }

    void ReleaseSequence()
    {
        std::vector<INPUT> batch;
        batch.reserve(4);
        {
            std::lock_guard<std::mutex> lock(g_stateMutex);
            ++g_sequence;
            g_stage = 0;
            g_wheelMode = false;
            g_triggerHeld = false;
            g_triggerDown.store(false, std::memory_order_relaxed);
            ReleaseSelectLocked(batch);
            if (g_triggerSentDown)
            {
                g_triggerSentDown = false;
                AppendBind(batch, g_trigger.load(std::memory_order_relaxed), false);
            }
            if (!batch.empty())
            {
                std::lock_guard<std::mutex> sendLock(g_sendMutex);
                Flush(batch, "Drag Edit release");
            }
        }
        g_timerCv.notify_all();
    }

    void ReleaseAll()
    {
        std::vector<INPUT> batch;
        batch.reserve(4);
        {
            std::lock_guard<std::mutex> lock(g_stateMutex);
            CancelSequenceLocked(batch);
            g_stage = 0;
            g_wheelMode = false;
            if (!batch.empty())
            {
                std::lock_guard<std::mutex> sendLock(g_sendMutex);
                Flush(batch, "Drag Edit cancel");
            }
        }
        g_timerCv.notify_all();
        pm::ReleaseAllHeldInputs();
    }

    void TimerThread()
    {
        std::unique_lock<std::mutex> lock(g_stateMutex);
        for (;;)
        {
            if (g_stop.load(std::memory_order_relaxed))
                break;
            if (g_stage == 0)
            {
                g_timerCv.wait(lock);
                continue;
            }
            const auto now = std::chrono::steady_clock::now();
            if (now < g_stageDue)
            {
                g_timerCv.wait_until(lock, g_stageDue);
                continue;
            }
            if (!g_triggerHeld || g_stageSequence != g_sequence
                || !g_enabled.load(std::memory_order_relaxed) || PauseActive())
            {
                g_stage = 0;
                continue;
            }
            std::vector<INPUT> batch;
            batch.reserve(4);
            const int trigger = g_trigger.load(std::memory_order_relaxed);
            const int confirm = g_confirm.load(std::memory_order_relaxed);
            const bool editStyle = g_editStyleMode.load(std::memory_order_relaxed);
            if (g_stage == 1)
            {
                const int editDelay = std::max(0, g_delayMs.load(std::memory_order_relaxed));
                if (g_wheelMode)
                {
                    AppendTap(batch, trigger);
                    if (editStyle)
                    {
                        g_stage = 0;
                        g_triggerHeld = false;
                        g_wheelMode = false;
                    }
                    else if (editDelay <= 0)
                    {
                        AppendTap(batch, confirm);
                        g_stage = 0;
                        g_triggerHeld = false;
                        g_wheelMode = false;
                    }
                    else
                    {
                        g_stage = 2;
                        g_stageDue = std::chrono::steady_clock::now() + std::chrono::milliseconds(editDelay);
                    }
                }
                else
                {
                    AppendBind(batch, trigger, true);
                    g_triggerSentDown = true;
                    if (editStyle)
                    {
                        g_stage = 0;
                    }
                    else if (editDelay <= 0)
                    {
                        AppendBind(batch, confirm, true);
                        g_selectHeld = true;
                        g_confirmDown.store(true, std::memory_order_relaxed);
                        g_stage = 0;
                    }
                    else
                    {
                        g_stage = 2;
                        g_stageDue = std::chrono::steady_clock::now() + std::chrono::milliseconds(editDelay);
                    }
                }
            }
            else if (g_stage == 2)
            {
                if (g_wheelMode)
                {
                    AppendTap(batch, confirm);
                    g_stage = 0;
                    g_triggerHeld = false;
                    g_wheelMode = false;
                }
                else
                {
                    AppendBind(batch, confirm, true);
                    g_selectHeld = true;
                    g_confirmDown.store(true, std::memory_order_relaxed);
                    g_stage = 0;
                }
            }
            if (!batch.empty())
            {
                std::lock_guard<std::mutex> sendLock(g_sendMutex);
                Flush(batch, "Drag Edit timed step");
            }
        }
        g_stage = 0;
    }

    bool IsToggleHotkey(UINT vk)
    {
        return vk != 0 && vk == g_hotkeys[kAuroraDragHotkeyToggle].load(std::memory_order_relaxed);
    }

    LRESULT CALLBACK KeyboardProc(int code, WPARAM wParam, LPARAM lParam)
    {
        if (code != HC_ACTION)
            return ::CallNextHookEx(g_keyboardHook, code, wParam, lParam);
        if (AuroraHotkeysSuspended())
            return ::CallNextHookEx(g_keyboardHook, code, wParam, lParam);

        const KBDLLHOOKSTRUCT* key = reinterpret_cast<const KBDLLHOOKSTRUCT*>(lParam);
        const bool down = wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN;
        const bool up = wParam == WM_KEYUP || wParam == WM_SYSKEYUP;
        if (!key || (!down && !up))
            return ::CallNextHookEx(g_keyboardHook, code, wParam, lParam);

        if ((key->flags & (LLKHF_INJECTED | LLKHF_LOWER_IL_INJECTED)) != 0)
            return ::CallNextHookEx(g_keyboardHook, code, wParam, lParam);
        if (g_hotkeyCapture.load(std::memory_order_relaxed))
            return ::CallNextHookEx(g_keyboardHook, code, wParam, lParam);

        const UINT vk = key->vkCode;
        auto edge = [&](UINT virtualKey) -> bool
        {
            const UINT index = virtualKey & 0xFFu;
            if (down)
            {
                if (g_hotkeyHeld[index].load(std::memory_order_relaxed))
                    return false;
                g_hotkeyHeld[index].store(true, std::memory_order_relaxed);
                return true;
            }
            if (up)
                g_hotkeyHeld[index].store(false, std::memory_order_relaxed);
            return false;
        };

        // Toggle is deliberately allowed while the menu is open and while the
        // macro is paused. It also clears a held Select, whatever the state.
        if (IsToggleHotkey(vk))
        {
            if (edge(vk))
                AuroraDragMacroToggleEnabled();
            return 1;
        }

        if (vk != 0 && vk == g_hotkeys[kAuroraDragHotkeyEditStyle].load(std::memory_order_relaxed))
        {
            if (edge(vk))
                g_editStyleToggleRequest.store(true, std::memory_order_relaxed);
            return 1;
        }

        // Direct optional mode keys and the cycle key change the active style
        // without editing by themselves. The next trigger uses the new mode.
        {
            static const int modeHotkeySlots[4] = {
                kAuroraDragHotkeyNormal, kAuroraDragHotkeyPickaxe,
                kAuroraDragHotkeyShotgun, kAuroraDragHotkeySprint
            };
            for (int index = 0; index < 4; ++index)
            {
                const UINT hotkey = g_hotkeys[modeHotkeySlots[index]].load(std::memory_order_relaxed);
                if (hotkey != 0 && vk == hotkey)
                {
                    if (edge(vk))
                        AuroraDragMacroSetMode(index + 1);
                    return 1;
                }
            }
            const UINT cycleKey = g_hotkeys[kAuroraDragHotkeyCycle].load(std::memory_order_relaxed);
            if (cycleKey != 0 && vk == cycleKey)
            {
                if (edge(vk) && AuroraDragMacroCycleEnabled())
                    AuroraDragMacroCycleStep();
                return 1;
            }
        }

        if (PauseActive())
            return ::CallNextHookEx(g_keyboardHook, code, wParam, lParam);

        if (g_enabled.load(std::memory_order_relaxed))
        {

            const int trigger = g_trigger.load(std::memory_order_relaxed);
            if (trigger > 0 && trigger < kAuroraDragMouseFirst
                && static_cast<int>(vk) == trigger)
            {
                if (down)
                {
                    edge(vk);
                    StartSequence(trigger, false);
                }
                else
                {
                    edge(vk);
                    ReleaseSequence();
                }
                return 1;
            }
        }

        return ::CallNextHookEx(g_keyboardHook, code, wParam, lParam);
    }

    LRESULT CALLBACK MouseProc(int code, WPARAM wParam, LPARAM lParam)
    {
        if (code != HC_ACTION)
            return ::CallNextHookEx(g_mouseHook, code, wParam, lParam);
        if (AuroraHotkeysSuspended())
            return ::CallNextHookEx(g_mouseHook, code, wParam, lParam);

        const MSLLHOOKSTRUCT* mouse = reinterpret_cast<const MSLLHOOKSTRUCT*>(lParam);
        if (!mouse || (mouse->flags & (LLMHF_INJECTED | LLMHF_LOWER_IL_INJECTED)) != 0)
            return ::CallNextHookEx(g_mouseHook, code, wParam, lParam);
        if (g_hotkeyCapture.load(std::memory_order_relaxed) || PauseActive() || !g_enabled.load(std::memory_order_relaxed))
            return ::CallNextHookEx(g_mouseHook, code, wParam, lParam);

        int bind = 0;
        bool down = false;
        bool up = false;
        bool wheel = false;
        switch (wParam)
        {
        case WM_LBUTTONDOWN: bind = kAuroraDragMouseLeft; down = true; break;
        case WM_LBUTTONUP: bind = kAuroraDragMouseLeft; up = true; break;
        case WM_RBUTTONDOWN: bind = kAuroraDragMouseRight; down = true; break;
        case WM_RBUTTONUP: bind = kAuroraDragMouseRight; up = true; break;
        case WM_MBUTTONDOWN: bind = kAuroraDragMouseMiddle; down = true; break;
        case WM_MBUTTONUP: bind = kAuroraDragMouseMiddle; up = true; break;
        case WM_XBUTTONDOWN:
            bind = HIWORD(mouse->mouseData) == XBUTTON1 ? kAuroraDragMouse4 : kAuroraDragMouse5;
            down = true;
            break;
        case WM_XBUTTONUP:
            bind = HIWORD(mouse->mouseData) == XBUTTON1 ? kAuroraDragMouse4 : kAuroraDragMouse5;
            up = true;
            break;
        case WM_MOUSEWHEEL:
            bind = static_cast<short>(HIWORD(mouse->mouseData)) > 0
                ? kAuroraDragMouseWheelUp : kAuroraDragMouseWheelDown;
            down = true;
            wheel = true;
            break;
        default:
            break;
        }

        if (bind == 0 || bind != g_trigger.load(std::memory_order_relaxed))
            return ::CallNextHookEx(g_mouseHook, code, wParam, lParam);

        if (down)
            StartSequence(bind, wheel);
        else if (up)
            ReleaseSequence();
        return 1;
    }

    void HookThread()
    {
        g_hookThreadId = ::GetCurrentThreadId();
        const HINSTANCE instance = ::GetModuleHandleW(nullptr);
        // Install both hooks independently: a keyboard hook failure must not
        // silently take mouse triggers down with it, and each is reported.
        HHOOK keyboard = ::SetWindowsHookExW(WH_KEYBOARD_LL, KeyboardProc, instance, 0);
        HHOOK mouse = ::SetWindowsHookExW(WH_MOUSE_LL, MouseProc, instance, 0);
        {
            std::lock_guard<std::mutex> lock(g_startMutex);
            g_keyboardHook = keyboard;
            g_mouseHook = mouse;
            g_keyboardHookOk.store(keyboard != nullptr, std::memory_order_relaxed);
            g_mouseHookOk.store(mouse != nullptr, std::memory_order_relaxed);
            g_hookOk.store(keyboard != nullptr && mouse != nullptr, std::memory_order_relaxed);
            g_hookReady = true;
        }
        g_startCv.notify_all();
        if (!keyboard && !mouse)
            return;

        MSG message = {};
        while (::GetMessageW(&message, nullptr, 0, 0) > 0)
        {
            ::TranslateMessage(&message);
            ::DispatchMessageW(&message);
        }
        if (g_mouseHook)
            ::UnhookWindowsHookEx(g_mouseHook);
        if (keyboard)
            ::UnhookWindowsHookEx(keyboard);
        g_mouseHook = nullptr;
        g_keyboardHook = nullptr;
    }
}

void AuroraDragMacroStart(HWND window)
{
    if (g_hookThread.joinable())
        return;
    g_window = window;
    g_stop.store(false, std::memory_order_relaxed);
    {
        std::lock_guard<std::mutex> lock(g_startMutex);
        g_hookReady = false;
        g_hookOk.store(false, std::memory_order_relaxed);
    }
    g_hookThread = std::thread(HookThread);
    {
        std::unique_lock<std::mutex> lock(g_startMutex);
        g_startCv.wait(lock, [] { return g_hookReady; });
    }
    g_timerThread = std::thread(TimerThread);
}

void AuroraDragMacroStop()
{
    if (!g_hookThread.joinable())
        return;
    {
        std::lock_guard<std::mutex> lock(g_stateMutex);
        g_stop.store(true, std::memory_order_relaxed);
    }
    g_timerCv.notify_all();
    if (g_hookThreadId != 0)
        ::PostThreadMessageW(g_hookThreadId, WM_QUIT, 0, 0);
    g_hookThread.join();
    if (g_timerThread.joinable())
        g_timerThread.join();
    ReleaseAll();
    g_window = nullptr;
}

void AuroraDragMacroTick()
{
    // Release once per transition. Releasing on every frame only re-took the
    // state lock for nothing.
    static bool released = false;
    const bool inactive = PauseActive() || !g_enabled.load(std::memory_order_relaxed);
    if (!inactive)
    {
        released = false;
        return;
    }
    if (released)
        return;
    released = true;
    ReleaseAll();
}

void AuroraDragMacroSetEnabled(bool enabled)
{
    if (g_enabled.exchange(enabled, std::memory_order_relaxed) == enabled)
        return;
    if (!enabled)
        ReleaseAll();
    AuroraAudioCue(AuroraSoundFeatureDragEdit, enabled);
}

bool AuroraDragMacroEnabled()
{
    return g_enabled.load(std::memory_order_relaxed);
}

void AuroraDragMacroToggleEnabled()
{
    AuroraDragMacroSetEnabled(!AuroraDragMacroEnabled());
}

void AuroraDragMacroSetPauseWhenMenuOpen(bool pause)
{
    g_pauseWhenMenuOpen.store(pause, std::memory_order_relaxed);
}

bool AuroraDragMacroPauseWhenMenuOpen()
{
    return g_pauseWhenMenuOpen.load(std::memory_order_relaxed);
}

bool AuroraDragMacroPausedByMenu()
{
    return g_enabled.load(std::memory_order_relaxed) && MenuVisible()
        && g_pauseWhenMenuOpen.load(std::memory_order_relaxed);
}

void AuroraDragMacroSetHotkeyCapture(bool capture)
{
    g_hotkeyCapture.store(capture, std::memory_order_relaxed);
}

void AuroraDragMacroSetCodes(int trigger, int confirm)
{
    const auto valid = [](int code)
    {
        return code == 0
            || (code > 0 && code <= 254)
            || (code >= kAuroraDragMouseFirst && code <= kAuroraDragMouseLast);
    };
    if (!valid(trigger) || !valid(confirm))
        return;
    if (trigger == g_trigger.load(std::memory_order_relaxed)
        && confirm == g_confirm.load(std::memory_order_relaxed))
        return;
    ReleaseAll();
    g_trigger.store(trigger, std::memory_order_relaxed);
    g_confirm.store(confirm, std::memory_order_relaxed);
}

int AuroraDragMacroTriggerCode()
{
    return g_trigger.load(std::memory_order_relaxed);
}

int AuroraDragMacroConfirmCode()
{
    return g_confirm.load(std::memory_order_relaxed);
}

void AuroraDragMacroSetTriggerSlot(int slot)
{
    g_triggerSlot.store(slot == 1 ? 1 : 0, std::memory_order_relaxed);
}

int AuroraDragMacroTriggerSlot()
{
    return g_triggerSlot.load(std::memory_order_relaxed);
}

void AuroraDragMacroSetConfirmSlot(int slot)
{
    g_confirmSlot.store(slot == 1 ? 1 : 0, std::memory_order_relaxed);
}

int AuroraDragMacroConfirmSlot()
{
    return g_confirmSlot.load(std::memory_order_relaxed);
}

void AuroraDragMacroSetHotkey(int index, int virtualKey)
{
    if (index < 0 || index >= kAuroraDragHotkeyCount || virtualKey < 0 || virtualKey > 254)
        return;
    g_hotkeys[index].store(static_cast<UINT>(virtualKey), std::memory_order_relaxed);
}

int AuroraDragMacroHotkey(int index)
{
    if (index < 0 || index >= kAuroraDragHotkeyCount)
        return 0;
    return static_cast<int>(g_hotkeys[index].load(std::memory_order_relaxed));
}

void AuroraDragMacroSetPrefixSlot(int slot)
{
    g_prefixSlot.store(slot == 1 ? 1 : 0, std::memory_order_relaxed);
}

int AuroraDragMacroPrefixSlot()
{
    return g_prefixSlot.load(std::memory_order_relaxed);
}

void AuroraDragMacroSetMode(int mode)
{
    g_mode.store(std::clamp(mode, 1, 4), std::memory_order_relaxed);
}

int AuroraDragMacroMode()
{
    return g_mode.load(std::memory_order_relaxed);
}

void AuroraDragMacroSetDelayMs(int milliseconds)
{
    g_delayMs.store(std::clamp(milliseconds, 0, 250), std::memory_order_relaxed);
}

int AuroraDragMacroDelayMs()
{
    return g_delayMs.load(std::memory_order_relaxed);
}

void AuroraDragMacroSetModeCodes(int pickaxe, int shotgun)
{
    g_pickaxe.store(pickaxe > 0 ? pickaxe : 0, std::memory_order_relaxed);
    g_shotgun.store(shotgun > 0 ? shotgun : 0, std::memory_order_relaxed);
}

int AuroraDragMacroPickaxeCode()
{
    return g_pickaxe.load(std::memory_order_relaxed);
}

int AuroraDragMacroShotgunCode()
{
    return g_shotgun.load(std::memory_order_relaxed);
}

void AuroraDragMacroSetSprintCode(int sprint)
{
    g_sprint.store(sprint > 0 ? sprint : 0, std::memory_order_relaxed);
}

int AuroraDragMacroSprintCode()
{
    return g_sprint.load(std::memory_order_relaxed);
}

bool AuroraDragMacroModeBindMissing()
{
    const int mode = g_mode.load(std::memory_order_relaxed);
    if (mode == 2)
        return g_pickaxe.load(std::memory_order_relaxed) <= 0;
    if (mode == 3)
        return g_shotgun.load(std::memory_order_relaxed) <= 0;
    if (mode == 4)
        return g_sprint.load(std::memory_order_relaxed) <= 0;
    return false;
}

bool AuroraDragMacroBindMissing()
{
    return g_trigger.load(std::memory_order_relaxed) <= 0
        || g_confirm.load(std::memory_order_relaxed) <= 0;
}

bool AuroraDragMacroHookActive()
{
    return g_hookOk.load(std::memory_order_relaxed);
}

bool AuroraDragMacroKeyboardHookActive()
{
    return g_keyboardHookOk.load(std::memory_order_relaxed);
}

bool AuroraDragMacroMouseHookActive()
{
    return g_mouseHookOk.load(std::memory_order_relaxed);
}

bool AuroraDragMacroTakeInputError(std::string& out)
{
    if (!g_inputErrorFlag.exchange(false, std::memory_order_relaxed))
        return false;
    std::lock_guard<std::mutex> lock(g_inputErrorMutex);
    out = g_lastInputError;
    return true;
}

unsigned long long AuroraDragMacroInputFailures()
{
    return g_inputFailures.load(std::memory_order_relaxed);
}

unsigned long long AuroraDragMacroActionCount()
{
    return g_actionCount.load(std::memory_order_relaxed);
}

void AuroraDragMacroTestTrigger()
{
    const int trigger = g_trigger.load(std::memory_order_relaxed);
    if (trigger <= 0)
        return;
    StartSequence(trigger, false);
    ReleaseSequence();
}

void AuroraDragMacroTestTriggerHold()
{
    const int trigger = g_trigger.load(std::memory_order_relaxed);
    if (trigger <= 0)
        return;
    StartSequence(trigger, false);
}

void AuroraDragMacroTestRelease()
{
    ReleaseSequence();
}

bool AuroraDragMacroConsumeEditStyleToggle()
{
    return g_editStyleToggleRequest.exchange(false, std::memory_order_relaxed);
}

bool AuroraDragMacroTriggerHeld()
{
    return g_triggerDown.load(std::memory_order_relaxed);
}

bool AuroraDragMacroConfirmHeld()
{
    return g_confirmDown.load(std::memory_order_relaxed);
}

void AuroraDragMacroPrepareSuspend()
{
    {
        std::lock_guard<std::mutex> lock(g_stateMutex);
        ++g_sequence;
        g_selectSequence = g_sequence;
        g_selectPending = false;
    }
    g_timerCv.notify_all();
    ReleaseAll();
    for (int i = 0; i < 256; ++i)
        g_hotkeyHeld[i].store(false, std::memory_order_relaxed);
    g_triggerDown.store(false, std::memory_order_relaxed);
    g_confirmDown.store(false, std::memory_order_relaxed);
}

void AuroraDragMacroClearLatches()
{
    {
        std::lock_guard<std::mutex> lock(g_stateMutex);
        ++g_sequence;
        g_selectSequence = g_sequence;
        g_selectPending = false;
        g_triggerHeld = false;
        g_selectHeld = false;
        g_triggerSentDown = false;
    }
    for (int i = 0; i < 256; ++i)
        g_hotkeyHeld[i].store(false, std::memory_order_relaxed);
    g_triggerDown.store(false, std::memory_order_relaxed);
    g_confirmDown.store(false, std::memory_order_relaxed);
}


void AuroraDragMacroSetEditStyleMode(bool editStyle)
{
    if (g_editStyleMode.exchange(editStyle, std::memory_order_relaxed) != editStyle)
        ReleaseAll();
}

bool AuroraDragMacroEditStyleMode()
{
    return g_editStyleMode.load(std::memory_order_relaxed);
}

void AuroraDragMacroSetPrefixDelayMs(int milliseconds)
{
    g_prefixDelayMs.store(std::clamp(milliseconds, 0, 250), std::memory_order_relaxed);
}

int AuroraDragMacroPrefixDelayMs()
{
    return g_prefixDelayMs.load(std::memory_order_relaxed);
}

void AuroraDragMacroSetCycleEnabled(bool enabled)
{
    g_cycleEnabled.store(enabled, std::memory_order_relaxed);
    g_cycleIndex.store(0, std::memory_order_relaxed);
}

bool AuroraDragMacroCycleEnabled()
{
    return g_cycleEnabled.load(std::memory_order_relaxed);
}

void AuroraDragMacroSetCycleCount(int count)
{
    g_cycleCount.store(std::clamp(count, 2, 3), std::memory_order_relaxed);
    g_cycleIndex.store(0, std::memory_order_relaxed);
}

int AuroraDragMacroCycleCount()
{
    return g_cycleCount.load(std::memory_order_relaxed);
}

void AuroraDragMacroSetCycleMode(int index, int mode)
{
    if (index < 0 || index >= 3)
        return;
    g_cycleModes[index].store(std::clamp(mode, 1, 4), std::memory_order_relaxed);
    g_cycleIndex.store(0, std::memory_order_relaxed);
}

int AuroraDragMacroCycleMode(int index)
{
    if (index < 0 || index >= 3)
        return 1;
    return g_cycleModes[index].load(std::memory_order_relaxed);
}

int AuroraDragMacroCycleStep()
{
    const int count = g_cycleCount.load(std::memory_order_relaxed);
    int index = g_cycleIndex.load(std::memory_order_relaxed);
    if (index < 0 || index >= count)
        index = 0;
    const int mode = g_cycleModes[index].load(std::memory_order_relaxed);
    g_cycleIndex.store((index + 1) % count, std::memory_order_relaxed);
    AuroraDragMacroSetMode(mode);
    return mode;
}
