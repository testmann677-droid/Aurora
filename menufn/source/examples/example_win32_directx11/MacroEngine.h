#pragma once

#include "Types.h"
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>
#include <windows.h>

namespace pm {

// Owns the dedicated capture/scan thread and the armed/miss state machine.
class MacroEngine {
public:
    MacroEngine() = default;
    ~MacroEngine();

    MacroEngine(const MacroEngine&) = delete;
    MacroEngine& operator=(const MacroEngine&) = delete;

    void Start(HWND overlayWindow);
    void Stop();

    void SetConfig(const AppConfig& config);
    void SetEnabled(bool enabled);
    void SetPauseWhenMenuOpen(bool pause) { pauseWhenMenuOpen_.store(pause, std::memory_order_relaxed); }
    bool PauseWhenMenuOpen() const { return pauseWhenMenuOpen_.load(std::memory_order_relaxed); }
    bool Enabled() const { return enabled_.load(std::memory_order_relaxed); }
    void RequestReinit()
    {
        reinit_.store(true, std::memory_order_relaxed);
        if (wakeEvent_) ::SetEvent(wakeEvent_);
    }

    EngineStatus Status() const;

    // Self-test support: run the same output calls a real shot uses and count
    // events Windows accepted through SendInput.
    bool FireForSelfTest(std::string& error);
    unsigned long long ActionCount() const;

private:
    void ThreadMain();

    HWND overlay_ = nullptr;
    std::thread thread_;
    std::atomic<bool> stop_{false};
    std::atomic<bool> enabled_{false};
    std::atomic<bool> reinit_{false};
    std::atomic<bool> pauseWhenMenuOpen_{true};

    mutable std::mutex configMutex_;
    AppConfig config_{};

    std::mutex idleMutex_;
    std::condition_variable idleCv_;
    HANDLE wakeEvent_ = nullptr;

    std::atomic<bool> armed_{false};
    std::atomic<bool> scanning_{false};
    std::atomic<bool> captureOk_{false};
    std::atomic<bool> waitingForTrigger_{false};
    std::atomic<float> scanHz_{0.0f};
    std::atomic<long long> lastFireMs_{-1};
    std::atomic<int> lastTriggerKind_{0};
    std::atomic<long long> lastEventMs_{-1};
    std::atomic<int> lastOutcome_{0};
    std::atomic<unsigned long long> actionCount_{0};

    mutable std::mutex errorMutex_;
    std::string captureError_;
    std::string inputError_;
};

} // namespace pm
