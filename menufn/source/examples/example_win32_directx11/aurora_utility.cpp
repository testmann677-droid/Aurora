#include "aurora_utility.h"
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

namespace
{
    std::atomic<bool> g_started{ false };
    std::atomic<bool> g_stop{ false };
    std::atomic<bool> g_hookOk{ false };
    std::atomic<bool> g_keyboardHookOk{ false };
    std::atomic<bool> g_mouseHookOk{ false };
    std::atomic<bool> g_pauseWhenMenuOpen{ true };

    std::atomic<bool> g_rapidEnabled{ false };
    std::atomic<int> g_rapidSelectedMode{ 0 };
    std::atomic<int> g_rapidDelayMs{ 5 };
    std::atomic<int> g_rapidEditSlot{ 0 };
    std::atomic<int> g_rapidSelectSlot{ 1 };
    std::atomic<bool> g_rapidResetEnabled{ false };
    std::atomic<int> g_rapidResetDelayMs{ 5 };
    std::atomic<int> g_rapidResetEditSlot{ 0 };
    std::atomic<int> g_rapidResetSelectSlot{ 0 };
    std::atomic<bool> g_pickupEnabled{ false };
    std::atomic<int> g_pickupDelayTenths{ 20 }; // 0.1 ms units (20 = 2.0 ms)
    std::atomic<bool> g_autoBuildEnabled{ true };
    std::atomic<int> g_autoBuildSlot{ 1 };
    std::atomic<int> g_pickupTrigger{ 0 };
    std::atomic<int> g_autoBuildTrigger{ VK_F11 };
    std::atomic<bool> g_wallEnabled{ false };
    std::atomic<int> g_wallActivation{ 'V' };
    std::atomic<int> g_wallShoot{ VK_LBUTTON };
    std::atomic<int> g_wallBuildSlot{ 1 };
    std::atomic<int> g_wallWallSlot{ 0 };
    std::atomic<int> g_wallBuild{ 0 };
    std::atomic<int> g_wallWall{ 0 };
    std::atomic<bool> g_wallHolding{ false };
    std::atomic<bool> g_wallKeyDown{ false };
    std::mutex g_wallMutex;

    std::atomic<bool> g_hotkeyCapture{ false };
    std::atomic<UINT> g_hotkeys[AuroraUtilityHotkeyCount] = {
        VK_F6, VK_F7, VK_F10, VK_F11
    };
    std::atomic<bool> g_hotkeyHeld[256] = {};

    std::atomic<bool> g_rapidHeld{ false };
    std::atomic<bool> g_rapidResetHeld{ false };
    // A wheel notch has no key-up, so wheel binds fire one sequence instead of
    // acting as a hold trigger.
    std::atomic<int> g_rapidEditPulse{ 0 };
    std::atomic<int> g_rapidResetPulse{ 0 };
    std::atomic<int> g_pickupPulse{ 0 };
    std::atomic<int> g_autoBuildPulse{ 0 };
    std::atomic<bool> g_pickupHeld{ false };
    std::atomic<bool> g_autoBuildHolding{ false };
    std::atomic<int> g_warning{ 0 };
    std::atomic<unsigned long long> g_actionCount{ 0 };
    std::atomic<int> g_pickupMeasuredMs{ -1 };
    std::atomic<int> g_pickupMeasuredTenths{ -1 };

    std::atomic<int> g_rapidEdit{ 0 };
    std::atomic<int> g_rapidSelect{ 0 };
    std::atomic<int> g_rapidEditAlt{ 0 };
    std::atomic<int> g_rapidSelectAlt{ 0 };
    std::atomic<int> g_rapidResetTrigger{ 0 };
    std::atomic<int> g_rapidResetEdit{ 0 };
    std::atomic<int> g_rapidSelectFirst{ 0 };
    std::atomic<int> g_pickup{ 0 };
    std::atomic<int> g_autoBuild{ 0 };

    HWND g_window = nullptr;
    HHOOK g_hook = nullptr;
    HHOOK g_mouseHook = nullptr;
    std::thread g_hookThread;
    std::thread g_worker;
    DWORD g_hookThreadId = 0;
    bool g_rapidKeyDown = false;
    bool g_rapidResetKeyDown = false;
    bool g_pickupKeyDown = false;
    bool g_autoKeyDown = false;

    std::mutex g_startMutex;
    std::condition_variable g_startCv;
    bool g_hookReady = false;

    std::mutex g_workMutex;
    std::condition_variable g_workCv;

    std::mutex g_autoMutex;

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

    bool IsMouseBind(int virtualKey)
    {
        return virtualKey == VK_LBUTTON || virtualKey == VK_RBUTTON || virtualKey == VK_MBUTTON
            || virtualKey == VK_XBUTTON1 || virtualKey == VK_XBUTTON2
            || virtualKey == kAuroraUtilityWheelUp || virtualKey == kAuroraUtilityWheelDown;
    }

    void SendWheel(int virtualKey)
    {
        INPUT input = {};
        input.type = INPUT_MOUSE;
        input.mi.dwFlags = MOUSEEVENTF_WHEEL;
        input.mi.mouseData = virtualKey == kAuroraUtilityWheelUp
            ? static_cast<DWORD>(WHEEL_DELTA) : static_cast<DWORD>(-WHEEL_DELTA);
        if (pm::SendInputChecked(&input, 1))
            g_actionCount.fetch_add(1, std::memory_order_relaxed);
        else
            g_warning.store(9, std::memory_order_relaxed);
    }

    void SendMouseBind(int virtualKey, bool down)
    {
        INPUT input = {};
        input.type = INPUT_MOUSE;
        switch (virtualKey)
        {
        case VK_LBUTTON:
            input.mi.dwFlags = down ? MOUSEEVENTF_LEFTDOWN : MOUSEEVENTF_LEFTUP;
            break;
        case VK_RBUTTON:
            input.mi.dwFlags = down ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_RIGHTUP;
            break;
        case VK_MBUTTON:
            input.mi.dwFlags = down ? MOUSEEVENTF_MIDDLEDOWN : MOUSEEVENTF_MIDDLEUP;
            break;
        case VK_XBUTTON1:
        case VK_XBUTTON2:
            input.mi.dwFlags = down ? MOUSEEVENTF_XDOWN : MOUSEEVENTF_XUP;
            input.mi.mouseData = virtualKey == VK_XBUTTON1 ? XBUTTON1 : XBUTTON2;
            break;
        default:
            return;
        }
        if (pm::SendInputChecked(&input, 1))
            g_actionCount.fetch_add(1, std::memory_order_relaxed);
        else
            g_warning.store(9, std::memory_order_relaxed);
    }

    void SendBind(int virtualKey, bool down)
    {
        if (virtualKey <= 0)
            return;
        if (virtualKey == kAuroraUtilityWheelUp || virtualKey == kAuroraUtilityWheelDown)
        {
            if (down)
                SendWheel(virtualKey);
            return;
        }
        if (IsMouseBind(virtualKey))
        {
            SendMouseBind(virtualKey, down);
            return;
        }

        INPUT input = {};
        input.type = INPUT_KEYBOARD;
        const UINT scan = ScanCodeFor(static_cast<UINT>(virtualKey));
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
        if (pm::SendInputChecked(&input, 1))
            g_actionCount.fetch_add(1, std::memory_order_relaxed);
        else
            g_warning.store(9, std::memory_order_relaxed);
    }

    void TapBind(int virtualKey)
    {
        if (virtualKey <= 0)
            return;
        if (virtualKey == kAuroraUtilityWheelUp || virtualKey == kAuroraUtilityWheelDown)
        {
            SendWheel(virtualKey);
            return;
        }
        if (IsMouseBind(virtualKey))
        {
            SendMouseBind(virtualKey, true);
            SendMouseBind(virtualKey, false);
            return;
        }

        INPUT inputs[2] = {};
        inputs[0].type = INPUT_KEYBOARD;
        const UINT scan = ScanCodeFor(static_cast<UINT>(virtualKey));
        if (scan != 0)
        {
            inputs[0].ki.wScan = static_cast<WORD>(scan & 0xFFu);
            inputs[0].ki.dwFlags = KEYEVENTF_SCANCODE;
            if (scan & 0xE000u)
                inputs[0].ki.dwFlags |= KEYEVENTF_EXTENDEDKEY;
        }
        else
        {
            inputs[0].ki.wVk = static_cast<WORD>(virtualKey);
        }
        inputs[1] = inputs[0];
        inputs[1].ki.dwFlags |= KEYEVENTF_KEYUP;
        if (pm::SendInputChecked(inputs, 2))
            g_actionCount.fetch_add(2, std::memory_order_relaxed);
        else
            g_warning.store(9, std::memory_order_relaxed);
    }

    // The key the user pressed is part of the macro output for every engine.
    // When the engine's own steps already start with that key, stepA equals
    // the trigger and nothing extra is sent.
    void TapPressedKey(int trigger, int stepA, int stepB = -1)
    {
        if (trigger > 0 && trigger != stepA && trigger != stepB)
            TapBind(trigger);
    }

    bool MenuVisible()
    {
        return g_window && ::IsWindowVisible(g_window) && !::IsIconic(g_window);
    }

    bool PauseActive()
    {
        return MenuVisible() && g_pauseWhenMenuOpen.load(std::memory_order_relaxed);
    }

    void WakeWorker()
    {
        // Round 31: take the work lock for real so a state change can never be
        // lost between the worker predicate check and its wait.
        { std::lock_guard<std::mutex> lock(g_workMutex); }
        g_workCv.notify_all();
    }

    void ClearHeldStates()
    {
        g_rapidHeld.store(false, std::memory_order_relaxed);
        g_rapidResetHeld.store(false, std::memory_order_relaxed);
        g_pickupHeld.store(false, std::memory_order_relaxed);
    }

    void ReleaseAutoHold()
    {
        std::lock_guard<std::mutex> lock(g_autoMutex);
        if (g_autoBuildHolding.exchange(false, std::memory_order_relaxed))
            SendBind(g_autoBuild.load(std::memory_order_relaxed), false);
    }

    void ToggleAutoHold()
    {
        std::lock_guard<std::mutex> lock(g_autoMutex);
        if (!g_autoBuildEnabled.load(std::memory_order_relaxed))
            return;
        const int code = g_autoBuild.load(std::memory_order_relaxed);
        if (code <= 0)
        {
            g_warning.store(4, std::memory_order_relaxed);
            return;
        }
        if (g_autoBuildHolding.load(std::memory_order_relaxed))
        {
            g_autoBuildHolding.store(false, std::memory_order_relaxed);
            SendBind(code, false);
        }
        else
        {
            g_autoBuildHolding.store(true, std::memory_order_relaxed);
            g_warning.store(0, std::memory_order_relaxed);
            SendBind(code, true);
        }
    }

    void ReleaseWallHold()
    {
        std::lock_guard<std::mutex> lock(g_wallMutex);
        if (g_wallHolding.exchange(false, std::memory_order_relaxed))
            SendBind(g_wallBuild.load(std::memory_order_relaxed), false);
    }

    // Shoot down: hold the Place Building bind. Shoot up: tap Wall while the
    // build key is still down, then release it. Short taps take the same path,
    // because the release event is what ends the sequence.
    void WallBegin()
    {
        std::lock_guard<std::mutex> lock(g_wallMutex);
        if (g_wallHolding.load(std::memory_order_relaxed))
            return;
        const int build = g_wallBuild.load(std::memory_order_relaxed);
        if (build <= 0)
        {
            g_warning.store(5, std::memory_order_relaxed);
            return;
        }
        g_warning.store(0, std::memory_order_relaxed);
        g_wallHolding.store(true, std::memory_order_relaxed);
        SendBind(build, true);
    }

    void WallEnd()
    {
        std::lock_guard<std::mutex> lock(g_wallMutex);
        if (!g_wallHolding.exchange(false, std::memory_order_relaxed))
            return;
        const int wall = g_wallWall.load(std::memory_order_relaxed);
        if (wall > 0)
            TapBind(wall);
        SendBind(g_wallBuild.load(std::memory_order_relaxed), false);
    }

    bool InterruptibleDelayTenths(int tenths, const std::atomic<bool>* held);

    // Waits without holding the worker hostage: a release, pause or shutdown
    // wakes it immediately. Returns false when the wait was cut short.
    // A zero delay still yields a 1 ms gap; Sleep(0) promises no gap at all.
    bool InterruptibleDelay(int milliseconds, const std::atomic<bool>* held)
    {
        return InterruptibleDelayTenths(std::max(1, milliseconds) * 10, held);
    }

    // Shared sub-millisecond wait used by Pickup. One tenth of a millisecond is
    // 100 microseconds; a waitable clock avoids any busy loop.
    bool InterruptibleDelayTenths(int tenths, const std::atomic<bool>* held)
    {
        const auto wait = std::chrono::microseconds(std::max(0, tenths) * 100);
        std::unique_lock<std::mutex> lock(g_workMutex);
        const bool interrupted = g_workCv.wait_for(lock, wait,
            [held]
            {
                return g_stop.load(std::memory_order_relaxed)
                    || (held && !held->load(std::memory_order_relaxed));
            });
        return !interrupted && !g_stop.load(std::memory_order_relaxed);
    }

    // One edit/select cycle. The caller repeats it, so a held macro can never
    // keep the worker inside this function.
    bool TwoStepCycle(int first, int second, int delayMs, std::atomic<bool>* held, int warningCode)
    {
        if (first <= 0 || second <= 0)
        {
            g_warning.store(warningCode, std::memory_order_relaxed);
            if (held)
                held->store(false, std::memory_order_relaxed);
            return false;
        }

        TapBind(first);
        if (!InterruptibleDelay(delayMs, held))
            return false;
        if (held && !held->load(std::memory_order_relaxed))
            return false;
        TapBind(second);
        return InterruptibleDelay(delayMs, held);
    }

    bool RunPickup(int key, int delayTenths)
    {
        if (key <= 0)
        {
            g_warning.store(3, std::memory_order_relaxed);
            g_pickupHeld.store(false, std::memory_order_relaxed);
            return false;
        }
        const auto tapStart = std::chrono::steady_clock::now();
        TapBind(key);
        if (!InterruptibleDelayTenths(delayTenths, &g_pickupHeld))
            return false;
        const long long elapsedUs = std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now() - tapStart).count();
        g_pickupMeasuredTenths.store(static_cast<int>(elapsedUs / 100), std::memory_order_relaxed);
        g_pickupMeasuredMs.store(static_cast<int>((elapsedUs + 500) / 1000), std::memory_order_relaxed);
        return g_pickupHeld.load(std::memory_order_relaxed);
    }

    void RunPickupOnce(int key, int delayMs)
    {
        if (key <= 0)
        {
            g_warning.store(3, std::memory_order_relaxed);
            return;
        }
        for (int tap = 0; tap < 3; ++tap)
        {
            TapBind(key);
            if (!InterruptibleDelay(delayMs, nullptr))
                return;
        }
    }

    void Worker()
    {
        // Normal priority keeps injection responsive without outranking the game.
        bool timerActive = false;
        for (;;)
        {
            {
                std::unique_lock<std::mutex> lock(g_workMutex);
                g_workCv.wait(lock, []
                {
                    return g_stop.load(std::memory_order_relaxed)
                        || g_rapidHeld.load(std::memory_order_relaxed)
                        || g_rapidResetHeld.load(std::memory_order_relaxed)
                        || g_rapidEditPulse.load(std::memory_order_relaxed) > 0
                        || g_rapidResetPulse.load(std::memory_order_relaxed) > 0
                        || g_pickupPulse.load(std::memory_order_relaxed) > 0
                        || g_autoBuildPulse.load(std::memory_order_relaxed) > 0
                        || g_pickupHeld.load(std::memory_order_relaxed);
                });
            }

            if (g_stop.load(std::memory_order_relaxed))
                break;

            if (!timerActive)
            {
                ::timeBeginPeriod(1);
                timerActive = true;
            }

            // Service one cycle per pass, so every active macro gets a turn and
            // releases are honoured between taps.
            if (g_autoBuildPulse.exchange(0, std::memory_order_relaxed) > 0)
                ToggleAutoHold();

            if (g_rapidEditPulse.exchange(0, std::memory_order_relaxed) > 0)
                TwoStepCycle(g_rapidEdit.load(std::memory_order_relaxed),
                    g_rapidSelect.load(std::memory_order_relaxed),
                    g_rapidDelayMs.load(std::memory_order_relaxed), nullptr, 1);

            if (g_rapidResetPulse.exchange(0, std::memory_order_relaxed) > 0)
                TwoStepCycle(g_rapidResetEdit.load(std::memory_order_relaxed),
                    g_rapidSelectFirst.load(std::memory_order_relaxed),
                    g_rapidResetDelayMs.load(std::memory_order_relaxed), nullptr, 2);

            if (g_pickupPulse.exchange(0, std::memory_order_relaxed) > 0)
                RunPickupOnce(g_pickup.load(std::memory_order_relaxed),
                    std::max(1, (g_pickupDelayTenths.load(std::memory_order_relaxed) + 5) / 10));

            if (g_rapidHeld.load(std::memory_order_relaxed))
                TwoStepCycle(g_rapidEdit.load(std::memory_order_relaxed),
                    g_rapidSelect.load(std::memory_order_relaxed),
                    g_rapidDelayMs.load(std::memory_order_relaxed), &g_rapidHeld, 1);

            if (g_rapidResetHeld.load(std::memory_order_relaxed))
                TwoStepCycle(g_rapidResetEdit.load(std::memory_order_relaxed),
                    g_rapidSelectFirst.load(std::memory_order_relaxed),
                    g_rapidResetDelayMs.load(std::memory_order_relaxed), &g_rapidResetHeld, 2);

            if (g_pickupHeld.load(std::memory_order_relaxed))
                RunPickup(g_pickup.load(std::memory_order_relaxed),
                    g_pickupDelayTenths.load(std::memory_order_relaxed));

            // Drop the enhanced timer resolution as soon as nothing is active.
            const bool active = g_rapidHeld.load(std::memory_order_relaxed)
                || g_rapidResetHeld.load(std::memory_order_relaxed)
                || g_pickupHeld.load(std::memory_order_relaxed)
                || g_rapidEditPulse.load(std::memory_order_relaxed) > 0
                || g_rapidResetPulse.load(std::memory_order_relaxed) > 0
                || g_pickupPulse.load(std::memory_order_relaxed) > 0
                || g_autoBuildPulse.load(std::memory_order_relaxed) > 0;
            if (!active && timerActive)
            {
                ::timeEndPeriod(1);
                timerActive = false;
            }
        }

        if (timerActive)
            ::timeEndPeriod(1);
    }

    bool HandlePhysicalInput(int vk, bool down, bool up)
    {
        if (AuroraHotkeysSuspended())
            return false;
        if (PauseActive())
        {
            if (g_rapidKeyDown || g_rapidResetKeyDown || g_pickupKeyDown || g_autoKeyDown)
            {
                g_rapidKeyDown = false;
                g_rapidResetKeyDown = false;
                g_pickupKeyDown = false;
                g_autoKeyDown = false;
                ClearHeldStates();
                ReleaseAutoHold();
                WakeWorker();
            }
            return false;
        }

        const int autoTrigger = g_autoBuildTrigger.load(std::memory_order_relaxed);
        if (g_autoBuildEnabled.load(std::memory_order_relaxed) && autoTrigger > 0 && vk == autoTrigger)
        {
            if (up)
            {
                g_autoKeyDown = false;
                return true;
            }
            if (down)
            {
                if (g_autoKeyDown)
                    return true;
                g_autoKeyDown = true;
                ToggleAutoHold();
                return true;
            }
        }

        if (g_rapidEnabled.load(std::memory_order_relaxed)
            && (vk == g_rapidEdit.load(std::memory_order_relaxed)
                || vk == g_rapidEditAlt.load(std::memory_order_relaxed)))
        {
            if (down)
            {
                if (g_rapidKeyDown)
                    return true;
                g_rapidKeyDown = true;
                g_rapidHeld.store(true, std::memory_order_relaxed);
                WakeWorker();
            }
            else if (up)
            {
                g_rapidKeyDown = false;
                g_rapidHeld.store(false, std::memory_order_relaxed);
                WakeWorker();
            }
            return true;
        }

        if (g_rapidResetEnabled.load(std::memory_order_relaxed)
            && vk == g_rapidResetTrigger.load(std::memory_order_relaxed))
        {
            if (down)
            {
                if (g_rapidResetKeyDown)
                    return true;
                g_rapidResetKeyDown = true;
                TapPressedKey(g_rapidResetTrigger.load(std::memory_order_relaxed),
                    g_rapidResetEdit.load(std::memory_order_relaxed),
                    g_rapidSelectFirst.load(std::memory_order_relaxed));
                g_rapidResetHeld.store(true, std::memory_order_relaxed);
                WakeWorker();
            }
            else if (up)
            {
                g_rapidResetKeyDown = false;
                g_rapidResetHeld.store(false, std::memory_order_relaxed);
                WakeWorker();
            }
            return true;
        }

        const int pickupTrigger = g_pickupTrigger.load(std::memory_order_relaxed) > 0
            ? g_pickupTrigger.load(std::memory_order_relaxed)
            : g_pickup.load(std::memory_order_relaxed);
        if (g_pickupEnabled.load(std::memory_order_relaxed)
            && vk == pickupTrigger)
        {
            if (down)
            {
                if (g_pickupKeyDown)
                    return true;
                g_pickupKeyDown = true;
                TapPressedKey(pickupTrigger, g_pickup.load(std::memory_order_relaxed));
                g_pickupHeld.store(true, std::memory_order_relaxed);
                WakeWorker();
            }
            else if (up)
            {
                g_pickupKeyDown = false;
                g_pickupHeld.store(false, std::memory_order_relaxed);
                WakeWorker();
            }
            return true;
        }

        return false;
    }

    // Wall Retake has one activation key that toggles its armed state. Returns
    // 1 when swallowed, -1 when the menu owns input, 0 when not the key.
    int HandleWallActivationKey(int vk, bool downKey, bool upKey)
    {
        if (AuroraHotkeysSuspended())
            return 0;
        const int wallActivation = g_wallActivation.load(std::memory_order_relaxed);
        if (wallActivation <= 0 || vk != wallActivation)
            return 0;
        if (PauseActive())
            return -1;
        if (downKey && !g_wallKeyDown.exchange(true, std::memory_order_relaxed))
        {
            const bool next = !g_wallEnabled.load(std::memory_order_relaxed);
            g_wallEnabled.store(next, std::memory_order_relaxed);
            if (next)
                AuroraAudioCue(AuroraSoundFeatureWallRetake, true);
            if (!next)
                ReleaseWallHold();
            g_warning.store(next ? 0 : g_warning.load(std::memory_order_relaxed),
                std::memory_order_relaxed);
        }
        else if (upKey)
        {
            g_wallKeyDown.store(false, std::memory_order_relaxed);
        }
        return 1;
    }

    // The physical Shoot event is never swallowed; the menu only leaves the
    // game alone while it is capturing input.
    bool HandleWallShoot(int vk, bool down, bool up)
    {
        if (AuroraHotkeysSuspended())
            return false;
        if (!g_wallEnabled.load(std::memory_order_relaxed)
            || vk != g_wallShoot.load(std::memory_order_relaxed)
            || (!down && !up))
            return false;
        if (!PauseActive())
        {
            if (down)
                WallBegin();
            else
                WallEnd();
        }
        else if (up)
        {
            // Releasing Shoot while the menu is open must not leave Place
            // Building held down in the game.
            ReleaseWallHold();
        }
        return true;
    }

    LRESULT CALLBACK KeyboardProc(int code, WPARAM wParam, LPARAM lParam)
    {
        if (code != HC_ACTION)
            return ::CallNextHookEx(g_hook, code, wParam, lParam);
        if (AuroraHotkeysSuspended())
            return ::CallNextHookEx(g_hook, code, wParam, lParam);

        const KBDLLHOOKSTRUCT* key = reinterpret_cast<const KBDLLHOOKSTRUCT*>(lParam);
        const bool down = wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN;
        const bool up = wParam == WM_KEYUP || wParam == WM_SYSKEYUP;
        if (!key || (!down && !up))
            return ::CallNextHookEx(g_hook, code, wParam, lParam);
        if ((key->flags & (LLKHF_INJECTED | LLKHF_LOWER_IL_INJECTED)) != 0)
            return ::CallNextHookEx(g_hook, code, wParam, lParam);
        pm::SignalInputActivity();

        if (g_hotkeyCapture.load(std::memory_order_relaxed))
            return ::CallNextHookEx(g_hook, code, wParam, lParam);

        // Wall Retake has one activation key that only toggles its armed
        // state. It does not inject anything until Shoot is pressed.
        const int wallResult = HandleWallActivationKey(static_cast<int>(key->vkCode), down, up);
        if (wallResult > 0)
            return 1;
        if (wallResult < 0)
            return ::CallNextHookEx(g_hook, code, wParam, lParam);
        // Round 26: the keyboard Shoot bind reaches the Wall Retake engine.
        if (HandleWallShoot(static_cast<int>(key->vkCode), down, up))
            return ::CallNextHookEx(g_hook, code, wParam, lParam);

        // Feature hotkeys work even while the menu is open and while the
        // macros themselves are paused.
        const UINT hotkeyVk = key->vkCode;
        for (int index = 0; index < AuroraUtilityHotkeyCount; ++index)
        {
            if (index == AuroraUtilityHotkeyAutoBuild)
                continue;
            const UINT hotkey = g_hotkeys[index].load(std::memory_order_relaxed);
            if (hotkey == 0 || hotkey != hotkeyVk)
                continue;
            if (down && !g_hotkeyHeld[hotkeyVk & 0xFFu].load(std::memory_order_relaxed))
            {
                g_hotkeyHeld[hotkeyVk & 0xFFu].store(true, std::memory_order_relaxed);
                if (index == AuroraUtilityHotkeyRapidEdit)
                {
                    if (AuroraUtilityRapidSelectedMode() == 1)
                        AuroraUtilitySetRapidResetEnabled(!AuroraUtilityRapidResetEnabled());
                    else
                        AuroraUtilitySetRapidEnabled(!AuroraUtilityRapidEnabled());
                }
                else if (index == AuroraUtilityHotkeyRapidReset)
                    AuroraUtilitySetRapidResetEnabled(!AuroraUtilityRapidResetEnabled());
                else if (index == AuroraUtilityHotkeyPickup)
                    AuroraUtilitySetPickupEnabled(!AuroraUtilityPickupEnabled());
                else
                    AuroraUtilitySetAutoBuildEnabled(!AuroraUtilityAutoBuildEnabled());
            }
            else if (up)
            {
                g_hotkeyHeld[hotkeyVk & 0xFFu].store(false, std::memory_order_relaxed);
            }
            return 1;
        }

        return HandlePhysicalInput(static_cast<int>(key->vkCode), down, up)
            ? 1 : ::CallNextHookEx(g_hook, code, wParam, lParam);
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
        pm::SignalInputActivity();

        int vk = 0;
        bool down = false;
        bool up = false;
        switch (wParam)
        {
        case WM_LBUTTONDOWN: vk = VK_LBUTTON; down = true; break;
        case WM_LBUTTONUP: vk = VK_LBUTTON; up = true; break;
        case WM_RBUTTONDOWN: vk = VK_RBUTTON; down = true; break;
        case WM_RBUTTONUP: vk = VK_RBUTTON; up = true; break;
        case WM_MBUTTONDOWN: vk = VK_MBUTTON; down = true; break;
        case WM_MBUTTONUP: vk = VK_MBUTTON; up = true; break;
        case WM_XBUTTONDOWN:
            vk = HIWORD(mouse->mouseData) == XBUTTON1 ? VK_XBUTTON1 : VK_XBUTTON2;
            down = true;
            break;
        case WM_XBUTTONUP:
            vk = HIWORD(mouse->mouseData) == XBUTTON1 ? VK_XBUTTON1 : VK_XBUTTON2;
            up = true;
            break;
        case WM_MOUSEWHEEL:
            vk = GET_WHEEL_DELTA_WPARAM(mouse->mouseData) > 0
                ? kAuroraUtilityWheelUp : kAuroraUtilityWheelDown;
            break;
        default:
            return ::CallNextHookEx(g_mouseHook, code, wParam, lParam);
        }

        if (HandleWallShoot(static_cast<int>(vk), down, up))
            return ::CallNextHookEx(g_mouseHook, code, wParam, lParam);
        // Round 26: the mouse Activation bind reaches the Wall Retake toggle.
        if (wParam != WM_MOUSEWHEEL)
        {
            const int wallKeyResult = HandleWallActivationKey(static_cast<int>(vk), down, up);
            if (wallKeyResult > 0)
                return 1;
            if (wallKeyResult < 0)
                return ::CallNextHookEx(g_mouseHook, code, wParam, lParam);
        }

        if (wParam == WM_MOUSEWHEEL)
        {
            // A notch is one-shot, so every wheel trigger runs exactly one
            // sequence instead of pretending to be a held key.
            if (PauseActive())
                return ::CallNextHookEx(g_mouseHook, code, wParam, lParam);

            bool handled = false;
            if (g_rapidEnabled.load(std::memory_order_relaxed)
                && (vk == g_rapidEdit.load(std::memory_order_relaxed)
                    || vk == g_rapidEditAlt.load(std::memory_order_relaxed)))
            {
                g_rapidEditPulse.fetch_add(1, std::memory_order_relaxed);
                handled = true;
            }
            if (g_rapidResetEnabled.load(std::memory_order_relaxed)
                && vk == g_rapidResetTrigger.load(std::memory_order_relaxed))
            {
                TapPressedKey(vk, g_rapidResetEdit.load(std::memory_order_relaxed),
                    g_rapidSelectFirst.load(std::memory_order_relaxed));
                g_rapidResetPulse.fetch_add(1, std::memory_order_relaxed);
                handled = true;
            }

            const int pickupTrigger = g_pickupTrigger.load(std::memory_order_relaxed) > 0
                ? g_pickupTrigger.load(std::memory_order_relaxed)
                : g_pickup.load(std::memory_order_relaxed);
            if (g_pickupEnabled.load(std::memory_order_relaxed)
                && vk == pickupTrigger)
            {
                TapPressedKey(vk, g_pickup.load(std::memory_order_relaxed));
                g_pickupPulse.fetch_add(1, std::memory_order_relaxed);
                handled = true;
            }

            const int autoTrigger = g_autoBuildTrigger.load(std::memory_order_relaxed);
            if (g_autoBuildEnabled.load(std::memory_order_relaxed) && autoTrigger > 0 && vk == autoTrigger)
            {
                g_autoBuildPulse.fetch_add(1, std::memory_order_relaxed);
                handled = true;
            }

            if (handled)
            {
                WakeWorker();
                return 1;
            }
            return ::CallNextHookEx(g_mouseHook, code, wParam, lParam);
        }

        return HandlePhysicalInput(vk, down, up)
            ? 1 : ::CallNextHookEx(g_mouseHook, code, wParam, lParam);
    }

    void HookThread()
    {
        // Hook callbacks are already boosted by Windows; normal priority avoids
        // stealing time from the game.
        g_hookThreadId = ::GetCurrentThreadId();
        // Install both hooks independently so one failure cannot hide the
        // other, and report each one separately.
        HHOOK hook = ::SetWindowsHookExW(WH_KEYBOARD_LL, KeyboardProc,
            ::GetModuleHandleW(nullptr), 0);
        HHOOK mouse = ::SetWindowsHookExW(WH_MOUSE_LL, MouseProc, ::GetModuleHandleW(nullptr), 0);
        {
            std::lock_guard<std::mutex> lock(g_startMutex);
            g_hook = hook;
            g_mouseHook = mouse;
            g_keyboardHookOk.store(hook != nullptr, std::memory_order_relaxed);
            g_mouseHookOk.store(mouse != nullptr, std::memory_order_relaxed);
            g_hookOk.store(hook != nullptr || mouse != nullptr, std::memory_order_relaxed);
            g_hookReady = true;
        }
        g_startCv.notify_all();
        if (!hook && !mouse)
            return;

        MSG message = {};
        while (::GetMessageW(&message, nullptr, 0, 0) > 0)
        {
            ::TranslateMessage(&message);
            ::DispatchMessageW(&message);
        }
        if (mouse)
            ::UnhookWindowsHookEx(mouse);
        if (hook)
            ::UnhookWindowsHookEx(hook);
        g_mouseHook = nullptr;
        g_hook = nullptr;
    }
}

void AuroraUtilityStart(HWND window)
{
    if (g_started.exchange(true, std::memory_order_relaxed))
        return;

    g_window = window;
    g_stop.store(false, std::memory_order_relaxed);
    g_rapidKeyDown = false;
    g_rapidResetKeyDown = false;
    g_pickupKeyDown = false;
    g_autoKeyDown = false;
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
    g_worker = std::thread(Worker);
}

void AuroraUtilityStop()
{
    if (!g_started.exchange(false, std::memory_order_relaxed))
        return;

    ClearHeldStates();
    ReleaseAutoHold();
    ReleaseWallHold();
    g_rapidKeyDown = false;
    g_rapidResetKeyDown = false;
    g_pickupKeyDown = false;
    g_autoKeyDown = false;
    g_wallKeyDown.store(false, std::memory_order_relaxed);
    g_stop.store(true, std::memory_order_relaxed);
    WakeWorker();
    if (g_hookThreadId != 0)
        ::PostThreadMessageW(g_hookThreadId, WM_QUIT, 0, 0);
    if (g_hookThread.joinable())
        g_hookThread.join();
    if (g_worker.joinable())
        g_worker.join();
    g_window = nullptr;
    g_hookThreadId = 0;
}

void AuroraUtilityTick()
{
    // Only react to a real pause transition instead of waking the worker on
    // every rendered frame.
    static bool wasPaused = false;
    const bool paused = PauseActive();
    if (paused == wasPaused)
        return;
    wasPaused = paused;
    if (!paused)
        return;

    ClearHeldStates();
    ReleaseAutoHold();
    ReleaseWallHold();
    WakeWorker();
}

void AuroraUtilitySetPauseWhenMenuOpen(bool pause)
{
    g_pauseWhenMenuOpen.store(pause, std::memory_order_relaxed);
}

void AuroraUtilitySetBindings(const AuroraUtilityBindings& bindings)
{
    g_rapidKeyDown = false;
    g_rapidResetKeyDown = false;
    g_pickupKeyDown = false;
    g_autoKeyDown = false;
    const int previousAuto = g_autoBuild.load(std::memory_order_relaxed);
    if (previousAuto != bindings.autoBuild && g_autoBuildHolding.load(std::memory_order_relaxed))
    {
        std::lock_guard<std::mutex> lock(g_autoMutex);
        if (g_autoBuildHolding.exchange(false, std::memory_order_relaxed))
            SendBind(previousAuto, false);
    }

    g_rapidEdit.store(bindings.rapidEdit, std::memory_order_relaxed);
    g_rapidEditAlt.store(bindings.rapidEditAlt, std::memory_order_relaxed);
    g_rapidSelect.store(bindings.rapidSelect, std::memory_order_relaxed);
    g_rapidSelectAlt.store(bindings.rapidSelectAlt, std::memory_order_relaxed);
    g_rapidResetTrigger.store(bindings.rapidResetTrigger, std::memory_order_relaxed);
    g_rapidResetEdit.store(bindings.rapidResetEdit, std::memory_order_relaxed);
    g_rapidSelectFirst.store(bindings.rapidSelectFirst, std::memory_order_relaxed);
    g_pickup.store(bindings.pickup, std::memory_order_relaxed);
    g_autoBuild.store(bindings.autoBuild, std::memory_order_relaxed);
    if (g_wallBuild.load(std::memory_order_relaxed) != bindings.wallBuild
        || g_wallWall.load(std::memory_order_relaxed) != bindings.wallWall)
        ReleaseWallHold();
    g_wallBuild.store(bindings.wallBuild, std::memory_order_relaxed);
    g_wallWall.store(bindings.wallWall, std::memory_order_relaxed);
}

AuroraUtilityBindings AuroraUtilityGetBindings()
{
    AuroraUtilityBindings bindings;
    bindings.rapidEdit = g_rapidEdit.load(std::memory_order_relaxed);
    bindings.rapidSelect = g_rapidSelect.load(std::memory_order_relaxed);
    bindings.rapidSelectAlt = g_rapidSelectAlt.load(std::memory_order_relaxed);
    bindings.rapidEditAlt = g_rapidEditAlt.load(std::memory_order_relaxed);
    bindings.rapidResetTrigger = g_rapidResetTrigger.load(std::memory_order_relaxed);
    bindings.rapidResetEdit = g_rapidResetEdit.load(std::memory_order_relaxed);
    bindings.rapidSelectFirst = g_rapidSelectFirst.load(std::memory_order_relaxed);
    bindings.pickup = g_pickup.load(std::memory_order_relaxed);
    bindings.autoBuild = g_autoBuild.load(std::memory_order_relaxed);
    bindings.wallBuild = g_wallBuild.load(std::memory_order_relaxed);
    bindings.wallWall = g_wallWall.load(std::memory_order_relaxed);
    return bindings;
}

void AuroraUtilitySetRapidSelectedMode(int mode)
{
    g_rapidSelectedMode.store(mode == 1 ? 1 : 0, std::memory_order_relaxed);
}

int AuroraUtilityRapidSelectedMode()
{
    return g_rapidSelectedMode.load(std::memory_order_relaxed);
}

void AuroraUtilitySetRapidEnabled(bool enabled)
{
    if (!enabled)
    {
        g_rapidKeyDown = false;
        g_rapidHeld.store(false, std::memory_order_relaxed);
        WakeWorker();
    }
    if (enabled && g_rapidResetEnabled.exchange(false, std::memory_order_relaxed))
    {
        // Rapid Edit and Rapid Reset are exclusive modes.
        g_rapidResetHeld.store(false, std::memory_order_relaxed);
        WakeWorker();
    }
    if (g_rapidEnabled.exchange(enabled, std::memory_order_relaxed) != enabled)
        AuroraAudioCue(AuroraSoundFeatureRapidEdit, enabled);
}

bool AuroraUtilityRapidEnabled()
{
    return g_rapidEnabled.load(std::memory_order_relaxed);
}

void AuroraUtilitySetRapidDelayMs(int milliseconds)
{
    g_rapidDelayMs.store(std::clamp(milliseconds, 0, 250), std::memory_order_relaxed);
}

int AuroraUtilityRapidDelayMs()
{
    return g_rapidDelayMs.load(std::memory_order_relaxed);
}

void AuroraUtilitySetRapidEditSlot(int slot)
{
    g_rapidEditSlot.store(slot == 1 ? 1 : 0, std::memory_order_relaxed);
}

int AuroraUtilityRapidEditSlot()
{
    return g_rapidEditSlot.load(std::memory_order_relaxed);
}

void AuroraUtilitySetRapidSelectSlot(int slot)
{
    g_rapidSelectSlot.store(slot == 1 ? 1 : 0, std::memory_order_relaxed);
}

int AuroraUtilityRapidSelectSlot()
{
    return g_rapidSelectSlot.load(std::memory_order_relaxed);
}

void AuroraUtilitySetRapidResetEnabled(bool enabled)
{
    if (!enabled)
    {
        g_rapidResetKeyDown = false;
        g_rapidResetHeld.store(false, std::memory_order_relaxed);
        WakeWorker();
    }
    if (enabled && g_rapidEnabled.exchange(false, std::memory_order_relaxed))
    {
        // Rapid Edit and Rapid Reset are exclusive modes.
        g_rapidHeld.store(false, std::memory_order_relaxed);
        WakeWorker();
    }
    if (g_rapidResetEnabled.exchange(enabled, std::memory_order_relaxed) != enabled)
        AuroraAudioCue(AuroraSoundFeatureRapidEdit, enabled);
}

bool AuroraUtilityRapidResetEnabled()
{
    return g_rapidResetEnabled.load(std::memory_order_relaxed);
}

void AuroraUtilitySetRapidResetDelayMs(int milliseconds)
{
    g_rapidResetDelayMs.store(std::clamp(milliseconds, 0, 250), std::memory_order_relaxed);
}

int AuroraUtilityRapidResetDelayMs()
{
    return g_rapidResetDelayMs.load(std::memory_order_relaxed);
}

void AuroraUtilitySetRapidResetEditSlot(int slot)
{
    g_rapidResetEditSlot.store(slot == 1 ? 1 : 0, std::memory_order_relaxed);
}

int AuroraUtilityRapidResetEditSlot()
{
    return g_rapidResetEditSlot.load(std::memory_order_relaxed);
}

void AuroraUtilitySetRapidResetSelectSlot(int slot)
{
    g_rapidResetSelectSlot.store(slot == 1 ? 1 : 0, std::memory_order_relaxed);
}

int AuroraUtilityRapidResetSelectSlot()
{
    return g_rapidResetSelectSlot.load(std::memory_order_relaxed);
}

void AuroraUtilitySetPickupEnabled(bool enabled)
{
    if (!enabled)
    {
        g_pickupKeyDown = false;
        g_pickupHeld.store(false, std::memory_order_relaxed);
        WakeWorker();
    }
    if (g_pickupEnabled.exchange(enabled, std::memory_order_relaxed) != enabled)
        AuroraAudioCue(AuroraSoundFeaturePickup, enabled);
}

bool AuroraUtilityPickupEnabled()
{
    return g_pickupEnabled.load(std::memory_order_relaxed);
}

void AuroraUtilitySetPickupDelayTenths(int tenthMilliseconds)
{
    // Round 24: a zero delay made the held worker spin with no wait; keep at
    // least one tenth of a millisecond between taps.
    // Round 31: a changed delay makes the old measured interval stale.
    const int clamped = std::clamp(tenthMilliseconds, 1, 2500);
    if (g_pickupDelayTenths.exchange(clamped, std::memory_order_relaxed) != clamped)
    {
        g_pickupMeasuredTenths.store(-1, std::memory_order_relaxed);
        g_pickupMeasuredMs.store(-1, std::memory_order_relaxed);
    }
}

int AuroraUtilityPickupDelayTenths()
{
    return g_pickupDelayTenths.load(std::memory_order_relaxed);
}

void AuroraUtilitySetPickupDelayMs(int milliseconds)
{
    const long long clamped = std::clamp(static_cast<long long>(milliseconds), 0LL, 250LL);
    g_pickupDelayTenths.store(static_cast<int>(std::clamp(clamped * 10, 1LL, 2500LL)), std::memory_order_relaxed);
}

int AuroraUtilityPickupDelayMs()
{
    return (g_pickupDelayTenths.load(std::memory_order_relaxed) + 5) / 10;
}

int AuroraUtilityPickupMeasuredMs()
{
    return g_pickupMeasuredMs.load(std::memory_order_relaxed);
}

int AuroraUtilityPickupMeasuredTenths()
{
    return g_pickupMeasuredTenths.load(std::memory_order_relaxed);
}

void AuroraUtilitySetPickupTrigger(int code)
{
    g_pickupKeyDown = false;
    g_pickupTrigger.store(code > 0 && code <= 255 ? code : 0, std::memory_order_relaxed);
}

int AuroraUtilityPickupTrigger()
{
    return g_pickupTrigger.load(std::memory_order_relaxed);
}

void AuroraUtilitySetAutoBuildEnabled(bool enabled)
{
    if (!enabled)
    {
        g_autoKeyDown = false;
        g_autoBuildPulse.store(0, std::memory_order_relaxed);
        ReleaseAutoHold();
        WakeWorker();
    }
    if (g_autoBuildEnabled.exchange(enabled, std::memory_order_relaxed) != enabled)
        AuroraAudioCue(AuroraSoundFeatureAutoBuild, enabled);
}

bool AuroraUtilityAutoBuildEnabled()
{
    return g_autoBuildEnabled.load(std::memory_order_relaxed);
}

void AuroraUtilitySetAutoBuildSlot(int slot)
{
    g_autoBuildSlot.store(slot < 0 ? -1 : (slot == 1 ? 1 : 0), std::memory_order_relaxed);
}

int AuroraUtilityAutoBuildSlot()
{
    return g_autoBuildSlot.load(std::memory_order_relaxed);
}

void AuroraUtilitySetAutoBuildTrigger(int code)
{
    g_autoKeyDown = false;
    g_autoBuildTrigger.store(code > 0 && code <= 255 ? code : 0, std::memory_order_relaxed);
}

int AuroraUtilityAutoBuildTrigger()
{
    return g_autoBuildTrigger.load(std::memory_order_relaxed);
}

void AuroraUtilitySetWallRetakeEnabled(bool enabled)
{
    if (!enabled)
        ReleaseWallHold();
    if (g_wallEnabled.exchange(enabled, std::memory_order_relaxed) != enabled)
        AuroraAudioCue(AuroraSoundFeatureWallRetake, enabled);
}

bool AuroraUtilityWallRetakeEnabled()
{
    return g_wallEnabled.load(std::memory_order_relaxed);
}

void AuroraUtilitySetWallRetakeActivation(int code)
{
    g_wallKeyDown.store(false, std::memory_order_relaxed);
    g_wallActivation.store(code > 0 && code <= 255 ? code : 0, std::memory_order_relaxed);
}

int AuroraUtilityWallRetakeActivation()
{
    return g_wallActivation.load(std::memory_order_relaxed);
}

void AuroraUtilitySetWallRetakeShoot(int code)
{
    g_wallShoot.store(code > 0 && code <= 255 ? code : 0, std::memory_order_relaxed);
}

int AuroraUtilityWallRetakeShoot()
{
    return g_wallShoot.load(std::memory_order_relaxed);
}

void AuroraUtilitySetWallRetakeSlots(int buildSlot, int wallSlot)
{
    g_wallBuildSlot.store(buildSlot == 1 ? 1 : 0, std::memory_order_relaxed);
    g_wallWallSlot.store(wallSlot == 1 ? 1 : 0, std::memory_order_relaxed);
}

int AuroraUtilityWallRetakeBuildSlot()
{
    return g_wallBuildSlot.load(std::memory_order_relaxed);
}

int AuroraUtilityWallRetakeWallSlot()
{
    return g_wallWallSlot.load(std::memory_order_relaxed);
}

bool AuroraUtilityWallRetakeHolding()
{
    return g_wallHolding.load(std::memory_order_relaxed);
}

void AuroraUtilitySetHotkey(int index, int virtualKey)
{
    if (index < 0 || index >= AuroraUtilityHotkeyCount || virtualKey < 0 || virtualKey > 254)
        return;
    // Round 24: the Auto Build entry in the Hotkeys view drives the same
    // trigger the hold engine reads, instead of a second dead copy.
    if (index == AuroraUtilityHotkeyAutoBuild)
        g_autoBuildTrigger.store(virtualKey, std::memory_order_relaxed);
    g_hotkeys[index].store(static_cast<UINT>(virtualKey), std::memory_order_relaxed);
}

int AuroraUtilityHotkey(int index)
{
    if (index < 0 || index >= AuroraUtilityHotkeyCount)
        return 0;
    if (index == AuroraUtilityHotkeyAutoBuild)
        return g_autoBuildTrigger.load(std::memory_order_relaxed);
    return static_cast<int>(g_hotkeys[index].load(std::memory_order_relaxed));
}

void AuroraUtilitySetHotkeyCapture(bool capture)
{
    g_hotkeyCapture.store(capture, std::memory_order_relaxed);
}

bool AuroraUtilityRapidHeld()
{
    return g_rapidHeld.load(std::memory_order_relaxed);
}

bool AuroraUtilityRapidResetHeld()
{
    return g_rapidResetHeld.load(std::memory_order_relaxed);
}

bool AuroraUtilityPickupHeld()
{
    return g_pickupHeld.load(std::memory_order_relaxed);
}

bool AuroraUtilityAutoBuildHolding()
{
    return g_autoBuildHolding.load(std::memory_order_relaxed);
}

bool AuroraUtilityHookActive()
{
    return g_hookOk.load(std::memory_order_relaxed);
}

bool AuroraUtilityKeyboardHookActive()
{
    return g_keyboardHookOk.load(std::memory_order_relaxed);
}

bool AuroraUtilityMouseHookActive()
{
    return g_mouseHookOk.load(std::memory_order_relaxed);
}

int AuroraUtilityWarningCode()
{
    return g_warning.load(std::memory_order_relaxed);
}

void AuroraUtilityTestKeyboardInput(int virtualKey, bool down)
{
    const bool up = !down;
    if (HandleWallActivationKey(virtualKey, down, up) != 0)
        return;
    HandlePhysicalInput(virtualKey, down, up);
}

void AuroraUtilityTestMouseInput(int virtualKey, bool down)
{
    const bool up = !down;
    if (HandleWallShoot(virtualKey, down, up))
        return;
    if (HandlePhysicalInput(virtualKey, down, up))
        return;
    WakeWorker();
}

unsigned long long AuroraUtilityActionCount()
{
    return g_actionCount.load(std::memory_order_relaxed);
}

void AuroraUtilityPrepareSuspend()
{
    ReleaseAutoHold();
    ReleaseWallHold();
    g_rapidHeld.store(false, std::memory_order_relaxed);
    g_rapidResetHeld.store(false, std::memory_order_relaxed);
    g_pickupHeld.store(false, std::memory_order_relaxed);
    g_rapidEditPulse.store(0, std::memory_order_relaxed);
    g_rapidResetPulse.store(0, std::memory_order_relaxed);
    g_pickupPulse.store(0, std::memory_order_relaxed);
    g_autoBuildPulse.store(0, std::memory_order_relaxed);
    g_rapidKeyDown = false;
    g_rapidResetKeyDown = false;
    g_pickupKeyDown = false;
    g_autoKeyDown = false;
    g_wallKeyDown.store(false, std::memory_order_relaxed);
    for (int i = 0; i < 256; ++i)
        g_hotkeyHeld[i].store(false, std::memory_order_relaxed);
    WakeWorker();
}

void AuroraUtilityClearLatches()
{
    ReleaseAutoHold();
    ReleaseWallHold();
    g_rapidHeld.store(false, std::memory_order_relaxed);
    g_rapidResetHeld.store(false, std::memory_order_relaxed);
    g_pickupHeld.store(false, std::memory_order_relaxed);
    g_rapidEditPulse.store(0, std::memory_order_relaxed);
    g_rapidResetPulse.store(0, std::memory_order_relaxed);
    g_pickupPulse.store(0, std::memory_order_relaxed);
    g_autoBuildPulse.store(0, std::memory_order_relaxed);
    g_rapidKeyDown = false;
    g_rapidResetKeyDown = false;
    g_pickupKeyDown = false;
    g_autoKeyDown = false;
    g_wallKeyDown.store(false, std::memory_order_relaxed);
    for (int i = 0; i < 256; ++i)
        g_hotkeyHeld[i].store(false, std::memory_order_relaxed);
    WakeWorker();
}
