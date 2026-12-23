#include "MacroEngine.h"
#include "aurora_suspend.h"
#include "KeyUtils.h"

#include "ColorMatcher.h"
#include "InputSimulator.h"
#include "ScreenCapture.h"

#include <algorithm>
#include <chrono>
#include <timeapi.h>

namespace pm {
namespace {

long long MsNow() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

bool ForegroundIsOurProcess(HWND panel) {
    // The Aurora menu is a normal, interactive window. Never inject into it
    // while it is open; a minimized or tray-hidden panel leaves the game free
    // to receive input.
    //
    // Cached for 25 ms: this ran several window syscalls on every 1 ms scanner
    // pass, and the answer cannot meaningfully change faster than that.
    static ULONGLONG lastCheck = 0;
    static bool lastResult = false;
    const ULONGLONG now = GetTickCount64();
    if (lastCheck != 0 && now - lastCheck < 25) return lastResult;
    lastCheck = now;

    bool result = false;
    if (panel && IsWindowVisible(panel) && !IsIconic(panel))
    {
        result = true;
    }
    else
    {
        const HWND foreground = GetForegroundWindow();
        if (foreground)
        {
            DWORD pid = 0;
            GetWindowThreadProcessId(foreground, &pid);
            result = pid == GetCurrentProcessId();
        }
    }
    lastResult = result;
    return result;
}

} // namespace

MacroEngine::~MacroEngine() { Stop(); }

void MacroEngine::Start(HWND overlayWindow) {
    if (thread_.joinable()) return;
    overlay_ = overlayWindow;
    stop_.store(false);
    if (!wakeEvent_)
        wakeEvent_ = ::CreateEventW(nullptr, FALSE, FALSE, nullptr);
    thread_ = std::thread(&MacroEngine::ThreadMain, this);
}

void MacroEngine::Stop() {
    {
        std::lock_guard<std::mutex> lock(idleMutex_);
        stop_.store(true);
    }
    idleCv_.notify_all();
    if (wakeEvent_) ::SetEvent(wakeEvent_);
    if (thread_.joinable()) thread_.join();
    if (wakeEvent_) {
        ::CloseHandle(wakeEvent_);
        wakeEvent_ = nullptr;
    }
}

void MacroEngine::SetConfig(const AppConfig& config) {
    std::lock_guard<std::mutex> lock(configMutex_);
    config_ = config;
}

void MacroEngine::SetEnabled(bool enabled) {
    {
        std::lock_guard<std::mutex> lock(idleMutex_);
        if (enabled_.load(std::memory_order_relaxed) == enabled) return;
        enabled_.store(enabled, std::memory_order_relaxed);
    }
    idleCv_.notify_all();
    if (wakeEvent_) ::SetEvent(wakeEvent_);
}

EngineStatus MacroEngine::Status() const {
    EngineStatus status;
    status.scanning = scanning_.load(std::memory_order_relaxed);
    status.armed = armed_.load(std::memory_order_relaxed);
    status.captureOk = captureOk_.load(std::memory_order_relaxed);
    status.waitingForTrigger = waitingForTrigger_.load(std::memory_order_relaxed);
    status.scanHz = scanHz_.load(std::memory_order_relaxed);
    status.lastTriggerKind = static_cast<TriggerOutcome>(lastTriggerKind_.load(std::memory_order_relaxed));
    status.lastOutcome = static_cast<TriggerOutcome>(lastOutcome_.load(std::memory_order_relaxed));

    const long long now = MsNow();
    const long long fired = lastFireMs_.load(std::memory_order_relaxed);
    if (fired >= 0) status.secondsSinceLastTrigger = static_cast<double>(now - fired) / 1000.0;
    const long long event = lastEventMs_.load(std::memory_order_relaxed);
    if (event >= 0) status.secondsSinceLastEvent = static_cast<double>(now - event) / 1000.0;

    std::lock_guard<std::mutex> lock(errorMutex_);
    status.captureError = captureError_;
    status.inputError = inputError_;
    return status;
}

bool MacroEngine::FireForSelfTest(std::string& error) {
    AppConfig cfg;
    {
        std::lock_guard<std::mutex> lock(configMutex_);
        cfg = config_;
    }
    error.clear();
    bool ok = SendLeftClick(error);
    if (ok)
        actionCount_.fetch_add(2, std::memory_order_relaxed);
    if (cfg.wallKey != 0) {
        std::string wallError;
        if (TapVirtualBind(cfg.wallKey, wallError))
            actionCount_.fetch_add(2, std::memory_order_relaxed);
        else {
            ok = false;
            error = wallError;
        }
    }
    if (cfg.pressPumpAtEnd && cfg.pumpKey != 0) {
        std::string pumpError;
        if (TapVirtualBind(cfg.pumpKey, pumpError))
            actionCount_.fetch_add(2, std::memory_order_relaxed);
        else {
            ok = false;
            error = pumpError;
        }
    }
    return ok;
}

unsigned long long MacroEngine::ActionCount() const {
    return actionCount_.load(std::memory_order_relaxed);
}

void MacroEngine::ThreadMain() {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    // The scanner work is tiny (a box copy plus an SSE2 pass), so normal
    // priority keeps it responsive without competing with the game.

    ScreenCapture capture;
    auto nextAttempt = std::chrono::steady_clock::now();
    auto nextScan = std::chrono::steady_clock::now();
    auto hzWindow = std::chrono::steady_clock::now();
    int tickCount = 0;
    bool haveFrame = false;
    bool lastA = false;
    bool lastB = false;
    bool armed = false;
    int missCount = 0;
    long long lastMissMs = 0;
    long long pendingFireMs = -1;
    bool idling = false;
    bool waitingForTrigger = false;
    bool timerActive = false;
    bool previousClickDown = false;
    bool previousComboDown = false;
    bool latchedClick = false;
    bool latchedCombo = false;
    bool buildHeld = false;
    UINT heldBuildKey = 0;
    bool needRearm = false;
    bool shootHeld = false;
    bool pumpPending = false;
    std::string lastError;

    auto releaseShoot = [&]()
    {
        if (!shootHeld)
            return;
        std::string ignored;
        SendVirtualBind(VK_LBUTTON, false, ignored);
        shootHeld = false;
    };

    auto releaseBuild = [&]()
    {
        if (!buildHeld)
            return;
        std::string ignored;
        SendVirtualBind(heldBuildKey, false, ignored);
        buildHeld = false;
        heldBuildKey = 0;
    };

    auto holdBuild = [&](const AppConfig& cfg)
    {
        if (buildHeld || cfg.buildHoldKey == 0)
            return;
        std::string error;
        if (SendVirtualBind(cfg.buildHoldKey, true, error))
        {
            buildHeld = true;
            heldBuildKey = cfg.buildHoldKey;
        }
        else
        {
            std::lock_guard<std::mutex> lock(errorMutex_);
            inputError_ = error;
        }
    };

    auto waitForDelay = [&](int milliseconds) -> bool
    {
        if (milliseconds <= 0)
            return enabled_.load(std::memory_order_relaxed) && !stop_.load(std::memory_order_relaxed);
        std::unique_lock<std::mutex> lock(idleMutex_);
        const bool interrupted = idleCv_.wait_for(lock, std::chrono::milliseconds(milliseconds),
            [this] { return stop_.load() || !enabled_.load(); });
        return !interrupted && enabled_.load(std::memory_order_relaxed) && !stop_.load(std::memory_order_relaxed);
    };

    auto tapWithCount = [&](UINT key, std::string& error) -> bool
    {
        if (key == 0)
            return true;
        if (!TapVirtualBind(key, error))
            return false;
        actionCount_.fetch_add(2, std::memory_order_relaxed);
        return true;
    };

    auto firePrefire = [&](const AppConfig& cfg, MacroPattern pattern, std::string& error)
    {
        bool ok = true;
        if (pattern == MacroPattern::Combo)
        {
            // Shoot: press and hold left mouse, wait the Shoot->Wall delay, tap
            // Wall, release Shoot. Place Building stays held by the caller until
            // the trigger is released; the pump runs after that release.
            if (!SendVirtualBind(VK_LBUTTON, true, error))
                return false;
            shootHeld = true;
            actionCount_.fetch_add(1, std::memory_order_relaxed);
            const int wallDelay = std::clamp(cfg.wallDelayMs, 0, 100);
            if (wallDelay > 0 && !waitForDelay(wallDelay))
            {
                releaseShoot();
                releaseBuild();
                pumpPending = false;
                return true;
            }
            if (cfg.wallKey != 0)
            {
                std::string wallError;
                if (!tapWithCount(cfg.wallKey, wallError))
                {
                    ok = false;
                    error = wallError;
                }
            }
            if (!SendVirtualBind(VK_LBUTTON, false, error))
                ok = false;
            shootHeld = false;
            if (ok)
                actionCount_.fetch_add(1, std::memory_order_relaxed);
            pumpPending = true;
            return ok;
        }

        // Shoot only: click, then release Place Building. Pump follows the
        // release after the configured pump delay.
        if (!SendLeftClick(error))
            return false;
        actionCount_.fetch_add(2, std::memory_order_relaxed);
        releaseBuild();
        if (cfg.pressPumpAtEnd && cfg.pumpKey != 0)
        {
            const int pumpDelay = std::clamp(cfg.pumpDelayMs, 0, 250);
            if (pumpDelay > 0 && !waitForDelay(pumpDelay))
                return true;
            if (!tapWithCount(cfg.pumpKey, error))
                ok = false;
        }
        return ok;
    };

    while (!stop_.load(std::memory_order_relaxed)) {
        // F5 is the on/off switch for the scanner. While it is off this thread
        // blocks, releases the DXGI duplication and never touches the desktop.
        if (!enabled_.load(std::memory_order_relaxed)) {
            releaseShoot();
            releaseBuild();
            pumpPending = false;
            needRearm = false;
            if (!idling) {
                idling = true;
                capture.Reset();
                haveFrame = false;
                lastA = false;
                lastB = false;
                armed = false;
                missCount = 0;
                pendingFireMs = -1;
                lastError.clear();
                waitingForTrigger = false;
                previousClickDown = false;
                previousComboDown = false;
                latchedClick = false;
                latchedCombo = false;
                buildHeld = false;
                heldBuildKey = 0;
                shootHeld = false;
                pumpPending = false;
                needRearm = false;
                armed_.store(false, std::memory_order_relaxed);
                scanning_.store(false, std::memory_order_relaxed);
                captureOk_.store(false, std::memory_order_relaxed);
                waitingForTrigger_.store(false, std::memory_order_relaxed);
                scanHz_.store(0.0f, std::memory_order_relaxed);
                {
                    std::lock_guard<std::mutex> lock(errorMutex_);
                    captureError_.clear();
                    inputError_.clear();
                }
                if (timerActive) {
                    timeEndPeriod(1);
                    timerActive = false;
                }
            }

            // Off state: sleep until enabled or stopped. No periodic polling.
            if (wakeEvent_)
                ::WaitForSingleObject(wakeEvent_, INFINITE);
            else
                ::Sleep(10);
            continue;
        }

        if (idling) {
            idling = false;
            const auto resume = std::chrono::steady_clock::now();
            nextAttempt = resume;
            nextScan = resume;
            hzWindow = resume;
            tickCount = 0;
            if (!timerActive) {
                timeBeginPeriod(1);
                timerActive = true;
            }
        }

        AppConfig cfg;
        {
            std::lock_guard<std::mutex> lock(configMutex_);
            cfg = config_;
        }

        // Global hotkey suspension also silences the scanner. Treat the
        // triggers as released so a held key cannot fire on resume and a
        // toggle cannot arm while Aurora is suspended.
        const bool suspended = AuroraHotkeysSuspended();
        const bool rawClickDown = !suspended && IsTriggerKeyDown(cfg.clickKey);
        const bool rawComboDown = !suspended && IsTriggerKeyDown(cfg.comboKey);
        if (suspended)
        {
            // While suspended no trigger counts as pressed. Keep the previous
            // state high so a key held across resume looks like a continued
            // hold, not a fresh key-down; a real release then press is needed.
            latchedClick = false;
            latchedCombo = false;
            previousClickDown = true;
            previousComboDown = true;
            pumpPending = false;
        }
        else if (cfg.triggerToggleMode)
        {
            if (rawClickDown && !previousClickDown) latchedClick = !latchedClick;
            if (rawComboDown && !previousComboDown) latchedCombo = !latchedCombo;
            previousClickDown = rawClickDown;
            previousComboDown = rawComboDown;
        }
        else
        {
            latchedClick = rawClickDown;
            latchedCombo = rawComboDown;
            previousClickDown = rawClickDown;
            previousComboDown = rawComboDown;
        }
        const bool activeClick = cfg.triggerToggleMode ? latchedClick : rawClickDown;
        const bool activeCombo = cfg.triggerToggleMode ? latchedCombo : rawComboDown;
        const MacroPattern activePattern = activeCombo ? MacroPattern::Combo
            : activeClick ? MacroPattern::Click : MacroPattern::None;

        // The macro cannot fire unless one of its trigger keys is down, so do
        // not capture while both are up. The short wait keeps key-press
        // latency low without spinning.
        if (activePattern == MacroPattern::None) {
            releaseShoot();
            releaseBuild();
            if (pumpPending && !suspended) {
                pumpPending = false;
                if (cfg.pressPumpAtEnd && cfg.pumpKey != 0) {
                    const int pumpDelay = std::clamp(cfg.pumpDelayMs, 0, 250);
                    if (pumpDelay <= 0 || waitForDelay(pumpDelay)) {
                        std::string pumpError;
                        if (!tapWithCount(cfg.pumpKey, pumpError)) {
                            std::lock_guard<std::mutex> lock(errorMutex_);
                            inputError_ = pumpError;
                        }
                    }
                }
            }
            needRearm = false;
            if (!waitingForTrigger) {
                waitingForTrigger = true;
                armed = false;
                missCount = 0;
                pendingFireMs = -1;
                needRearm = false;
                haveFrame = false;
                lastA = false;
                lastB = false;
                armed_.store(false, std::memory_order_relaxed);
                scanning_.store(false, std::memory_order_relaxed);
                captureOk_.store(false, std::memory_order_relaxed);
                waitingForTrigger_.store(true, std::memory_order_relaxed);
                scanHz_.store(0.0f, std::memory_order_relaxed);
                hzWindow = std::chrono::steady_clock::now();
                tickCount = 0;
                if (timerActive) {
                    timeEndPeriod(1);
                    timerActive = false;
                }
            }

            // Armed but no trigger held: wake on any physical key or mouse
            // change from the low-level hooks, or after 50 ms as a safety net.
            HANDLE activity = pm::InputActivityEvent();
            HANDLE waits[2] = { wakeEvent_, activity };
            if (wakeEvent_ && activity)
                ::WaitForMultipleObjects(2, waits, FALSE, 250);
            else if (wakeEvent_)
                ::WaitForSingleObject(wakeEvent_, 250);
            else
                ::Sleep(1);
            continue;
        }

        if (waitingForTrigger) {
            waitingForTrigger = false;
            waitingForTrigger_.store(false, std::memory_order_relaxed);
            const auto resume = std::chrono::steady_clock::now();
            nextAttempt = resume;
            nextScan = resume;
            hzWindow = resume;
            tickCount = 0;
        }
        if (!timerActive) {
            timeBeginPeriod(1);
            timerActive = true;
        }

        const bool menuPaused = pauseWhenMenuOpen_.load(std::memory_order_relaxed)
            && ForegroundIsOurProcess(overlay_);
        if (menuPaused)
        {
            // Never leave synthetic keys held under the settings window.
            releaseShoot();
            releaseBuild();
        }
        else if (!buildHeld && !needRearm)
        {
            // The second Place Building bind stays down for the whole armed
            // cycle. It is released by the shot sequence below.
            holdBuild(cfg);
        }

        const auto now = std::chrono::steady_clock::now();
        if (now < nextScan) {
            // Sleep until the next scan is due (woken early by stop/enable).
            const auto remaining = std::chrono::duration_cast<std::chrono::microseconds>(nextScan - now).count();
            const DWORD waitMs = static_cast<DWORD>(std::clamp<long long>((remaining + 999) / 1000, 1, 50));
            if (wakeEvent_)
                ::WaitForSingleObject(wakeEvent_, waitMs);
            else
                ::Sleep(1);
            continue;
        }

        if (reinit_.exchange(false, std::memory_order_relaxed)) capture.Reset();

        bool captureOk = false;
        bool evaluated = false;
        bool freshFrame = false;
        bool color1 = false;
        bool color2 = false;

        if (now < nextAttempt) {
            const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(nextAttempt - now).count();
            const DWORD waitMs = static_cast<DWORD>(std::clamp<long long>(remaining, 1, 50));
            if (wakeEvent_)
                ::WaitForSingleObject(wakeEvent_, waitMs);
            else
                ::Sleep(1);
        } else {
            FrameView view{};
            std::string error;
            const CaptureState state = capture.Acquire(cfg.box, view, error);

            if (state == CaptureState::Frame) {
                const ColorBounds bounds1 = MakeBounds(cfg.target[0], cfg.tolerance);
                const ColorBounds bounds2 = MakeBounds(cfg.target[1], cfg.tolerance);
                ScanFrame(view.pixels, view.width, view.height, view.stride, bounds1, bounds2, color1, color2);
                capture.EndFrame();

                lastA = color1;
                lastB = color2;
                haveFrame = true;
                captureOk = true;
                evaluated = true;
                freshFrame = true;
            } else if (state == CaptureState::NoFrame) {
                // The desktop is static. DDA only delivers frames on change, so
                // the previous frame's match flags are reused; otherwise a
                // static screen could never reach the miss threshold.
                captureOk = true;
                if (haveFrame) {
                    evaluated = true;
                    color1 = lastA;
                    color2 = lastB;
                }
                // The fast loop never blocks inside the no-frame branch. The
                // pacing wait at the top of the loop wakes on the scan rate or
                // immediately when the engine is stopped or reconfigured.
            } else {
                releaseBuild();
                needRearm = false;
                haveFrame = false;
                missCount = 0;
                armed = false;
                pendingFireMs = -1;
                captureOk = false;
                if (error != lastError) {
                    lastError = error;
                    std::lock_guard<std::mutex> lock(errorMutex_);
                    captureError_ = error;
                    inputError_.clear();
                }
                nextAttempt = now + std::chrono::milliseconds(250);
                if (wakeEvent_)
                    ::WaitForSingleObject(wakeEvent_, 2);
                else
                    ::Sleep(2);
            }

            if (captureOk && !lastError.empty()) {
                lastError.clear();
                std::lock_guard<std::mutex> lock(errorMutex_);
                captureError_.clear();
            }
        }

        // User-selected scan rate (1-50 ms, 20-1000 Hz). AcquireNextFrame now
        // polls with a 0 ms timeout, so this single wait paces the faster loop
        // and the wake event cuts the wait short on stop, enable or box change.
        nextScan = now + std::chrono::milliseconds(pm::PrefireWaitMs(cfg.scanRateMs));

        const bool enabled = enabled_.load(std::memory_order_relaxed);
        if (!enabled) {
            armed = false;
            missCount = 0;
            pendingFireMs = -1;
        } else if (evaluated) {
            const long long nowMs = MsNow();
            if (color1 || color2) {
                if (needRearm)
                {
                    holdBuild(cfg);
                    needRearm = false;
                }
                armed = true;
                missCount = 0;
                lastMissMs = nowMs;
                pendingFireMs = -1; // A colour returned: cancel a pending click.
            } else if (armed) {
                // Count confirmed misses, never polling attempts. A fresh frame
                // with no colour counts immediately; while DDA reports a static
                // desktop, one miss is counted per full frame period instead of
                // once per 1 ms wake-up.
                if (freshFrame)
                {
                    ++missCount;
                    lastMissMs = nowMs;
                }
                else if (nowMs - lastMissMs >= kMissFramePeriodMs)
                {
                    const long long periods = (nowMs - lastMissMs) / kMissFramePeriodMs;
                    missCount += static_cast<int>(std::min<long long>(periods, 100));
                    lastMissMs += periods * kMissFramePeriodMs;
                }

                const int threshold = cfg.missThresholdEnabled ? std::max(1, cfg.missThreshold) : 1;
                if (pendingFireMs < 0 && missCount >= threshold) {
                    // Both colours have been gone for the required frames.
                    pendingFireMs = nowMs + std::clamp(cfg.triggerDelayMs, 0, kMaxTriggerDelayMs);
                }
                if (pendingFireMs >= 0 && nowMs >= pendingFireMs) {
                    armed = false;
                    missCount = 0;
                    pendingFireMs = -1;
                    const long long lastFire = lastFireMs_.load(std::memory_order_relaxed);

                    if (lastFire >= 0 && nowMs - lastFire < std::clamp(cfg.cooldownMs, 0, 2000)) {
                        lastOutcome_.store(static_cast<int>(TriggerOutcome::Cooldown));
                        lastEventMs_.store(nowMs);
                    } else if (pauseWhenMenuOpen_.load(std::memory_order_relaxed)
                        && ForegroundIsOurProcess(overlay_)) {
                        lastOutcome_.store(static_cast<int>(TriggerOutcome::ForegroundBlocked));
                        lastEventMs_.store(nowMs);
                    } else {
                        const MacroPattern pattern = activePattern;
                        if (pattern == MacroPattern::None) {
                            lastOutcome_.store(static_cast<int>(TriggerOutcome::NoModifier));
                            lastEventMs_.store(nowMs);
                        } else {
                            std::string inputError;
                            needRearm = true;
                            const bool fired = firePrefire(cfg, pattern, inputError);
                            const long long afterMs = MsNow();
                            lastEventMs_.store(afterMs);
                            if (fired) {
                                lastFireMs_.store(afterMs);
                                const TriggerOutcome kind = pattern == MacroPattern::Combo
                                                                ? TriggerOutcome::FiredCombo
                                                                : TriggerOutcome::FiredClick;
                                lastOutcome_.store(static_cast<int>(kind));
                                lastTriggerKind_.store(static_cast<int>(kind));
                                std::lock_guard<std::mutex> lock(errorMutex_);
                                inputError_.clear();
                                if (cfg.triggerToggleMode && cfg.toggleShootOnce) {
                                    // Shoot once: drop the toggle latch. The next
                                    // physical press arms the next single shot.
                                    latchedClick = false;
                                    latchedCombo = false;
                                }
                            } else {
                                lastOutcome_.store(static_cast<int>(TriggerOutcome::SendFailed));
                                std::lock_guard<std::mutex> lock(errorMutex_);
                                inputError_ = inputError;
                            }
                        }
                    }
                }
            }
        }

        armed_.store(armed, std::memory_order_relaxed);
        scanning_.store(captureOk, std::memory_order_relaxed);
        captureOk_.store(captureOk, std::memory_order_relaxed);

        ++tickCount;
        const auto after = std::chrono::steady_clock::now();
        const auto elapsed = std::chrono::duration<double, std::milli>(after - hzWindow).count();
        if (elapsed >= 500.0) {
            scanHz_.store(captureOk ? static_cast<float>(tickCount * 1000.0 / elapsed) : 0.0f,
                          std::memory_order_relaxed);
            tickCount = 0;
            hzWindow = after;
        }
    }

    releaseShoot();
    releaseBuild();
    armed_.store(false);
    scanning_.store(false);
    captureOk_.store(false);
    waitingForTrigger_.store(false);
    scanHz_.store(0.0f);
    capture.Reset();

    if (timerActive) timeEndPeriod(1);
    CoUninitialize();
}

} // namespace pm
