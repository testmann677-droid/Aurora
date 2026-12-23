#pragma once

#include "KeyUtils.h"

#include <windows.h>
#include <algorithm>
#include <cstdint>
#include <string>

namespace pm {

// Fixed macro cooldown required by the specification.
constexpr int kCooldownMs = 300;
constexpr int kDefaultTolerance = 15;
constexpr int kDefaultMissThreshold = 2;
constexpr int kDefaultTriggerDelayMs = 0;
constexpr int kMaxTriggerDelayMs = 500;
// PixelMacro v2 fast loop: poll the duplication immediately, then pace the
// capture loop with the configurable scan rate instead of a blocking timeout.
constexpr UINT kAcquireTimeoutMs = 0;
// Default scan rate in milliseconds. The range keeps the slider useful from
// 20 Hz up to 1000 Hz while the engine waits between polls with the wake event.
constexpr int kDefaultScanRateMs = 1;
constexpr int kMinScanRateMs = 1;
constexpr int kMaxScanRateMs = 50;
constexpr int kScanIntervalMs = kDefaultScanRateMs;

inline int PrefireHzFromMs(int milliseconds) {
    const int ms = std::clamp(milliseconds, kMinScanRateMs, kMaxScanRateMs);
    return 1000 / ms;
}

inline int PrefireScanMsFromHz(int hz) {
    if (hz <= 0) return kMaxScanRateMs;
    const int ms = (1000 + hz / 2) / hz;
    return std::clamp(ms, kMinScanRateMs, kMaxScanRateMs);
}

inline int PrefireWaitMs(int scanRateMs) {
    return std::clamp(scanRateMs, kMinScanRateMs, kMaxScanRateMs);
}
// A "miss frame" is one confirmed frame period without the target colour. DDA
// only delivers frames when the desktop changes, so counting polling attempts
// made the miss threshold depend on how often the scanner thread woke up.
constexpr int kMissFramePeriodMs = 16;

// Trigger keys are stored as virtual-key codes so the UI can record any key.
// The defaults preserve the original Left Shift click and Left Alt combo.
inline constexpr UINT kDefaultClickTrigger = VK_LSHIFT;
inline constexpr UINT kDefaultComboTrigger = VK_LMENU;

// One user-selected target colour. Values are raw sRGB bytes exactly as DXGI
// delivers them (B8G8R8A8), so no colour-space conversion is applied.
struct TargetColor {
    std::uint8_t r = 0;
    std::uint8_t g = 0;
    std::uint8_t b = 0;
    bool set = false;
};

struct AppConfig {
    TargetColor target[2];
    int tolerance = kDefaultTolerance;
    int missThreshold = kDefaultMissThreshold;
    bool missThresholdEnabled = true;
    bool triggerToggleMode = false;
    int triggerDelayMs = kDefaultTriggerDelayMs;
    int cooldownMs = kCooldownMs;
    int scanRateMs = kDefaultScanRateMs;
    UINT clickKey = kDefaultClickTrigger;
    UINT comboKey = kDefaultComboTrigger;
    // Resolved from the Keybinds page every frame. buildHoldKey is the second
    // Place Building bind; wallKey and pumpKey are the Wall and Shotgun binds.
    UINT buildHoldKey = 0;
    UINT wallKey = 0;
    UINT pumpKey = 0;
    bool pressPumpAtEnd = false;
    int pumpDelayMs = 0;
    int wallDelayMs = 0; // Shoot -> Wall delay for Shoot + Wall (0..100 ms)
    bool toggleShootOnce = false;
    RECT box{710, 350, 1210, 730}; // left, top, right (exclusive), bottom (exclusive)
    bool drawBox = false;
    bool overlayStatusEnabled = false;
    bool overlayStatusLocked = true;
    int overlayStatusX = 40;
    int overlayStatusY = 140;
    double boxNorm[4] = { 0.0, 0.0, 0.0, 0.0 };
    bool boxNormValid = false;
};

enum class TriggerOutcome : int {
    None = 0,
    FiredCombo,
    FiredClick,
    NoModifier,
    Cooldown,
    ForegroundBlocked,
    SendFailed,
};

struct EngineStatus {
    bool scanning = false;
    bool armed = false;
    bool captureOk = false;
    bool waitingForTrigger = false;
    float scanHz = 0.0f;
    double secondsSinceLastTrigger = -1.0;
    TriggerOutcome lastTriggerKind = TriggerOutcome::None;
    double secondsSinceLastEvent = -1.0;
    TriggerOutcome lastOutcome = TriggerOutcome::None;
    std::string captureError;
    std::string inputError;
};

inline int BoxWidth(const RECT& r) { return r.right - r.left; }
inline int BoxHeight(const RECT& r) { return r.bottom - r.top; }

inline void ClampConfig(AppConfig& c) {
    c.tolerance = std::clamp(c.tolerance, 0, 255);
    c.missThreshold = std::clamp(c.missThreshold, 1, 10);
    c.triggerDelayMs = std::clamp(c.triggerDelayMs, 0, kMaxTriggerDelayMs);
    c.cooldownMs = std::clamp(c.cooldownMs, 0, 2000);
    c.wallDelayMs = std::clamp(c.wallDelayMs, 0, 100);
    c.pumpDelayMs = std::clamp(c.pumpDelayMs, 0, 250);
    c.scanRateMs = std::clamp(c.scanRateMs, kMinScanRateMs, kMaxScanRateMs);
    // 0 means unbound on purpose; only an invalid bound key falls back to the default.
    if (c.clickKey > 0xFF || (c.clickKey != 0 && !IsBindableTriggerKey(c.clickKey))) c.clickKey = kDefaultClickTrigger;
    if (c.comboKey != 0 && !IsBindableTriggerKey(c.comboKey)) c.comboKey = 0;
    c.buildHoldKey = c.buildHoldKey > 0xFF ? 0 : c.buildHoldKey;
    c.wallKey = c.wallKey > 0xFF ? 0 : c.wallKey;
    c.pumpKey = c.pumpKey > 0xFF ? 0 : c.pumpKey;

    const int vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
    const int vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    const int vw = std::max(1, GetSystemMetrics(SM_CXVIRTUALSCREEN));
    const int vh = std::max(1, GetSystemMetrics(SM_CYVIRTUALSCREEN));

    int w = std::clamp(BoxWidth(c.box), 1, vw);
    int h = std::clamp(BoxHeight(c.box), 1, vh);
    int x = std::clamp(static_cast<int>(c.box.left), vx, vx + vw - w);
    int y = std::clamp(static_cast<int>(c.box.top), vy, vy + vh - h);
    c.box = RECT{x, y, x + w, y + h};
}

} // namespace pm
