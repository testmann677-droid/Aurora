#include "aurora_prefire.h"
#include "aurora_audio.h"

// Implemented in main.cpp; rebinding a trigger should survive a restart even
// when the user does not press Save afterwards.
void AuroraRequestConfigSave();

#include "aurora_pages.h"
#include "aurora_suspend.h"
#include "imgui_settings.h"
#include "KeyUtils.h"
#include "MacroEngine.h"
#include "ScanBoxOverlay.h"
#include "ScanBoxEditor.h"
#include "PrefireStatusOverlay.h"
#include "ScreenColorPicker.h"
#include "DxgiSnapshot.h"

#include <cstdint>
#include <cstdio>

#include <dwmapi.h>
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

int AuroraWallAnalyzerHotkey();
void AuroraHotkeyLabelFor(char* buffer, int size, int vk, int mods);

namespace {

pm::AppConfig g_config;
pm::MacroEngine g_engine;
pm::ScanBoxOverlay g_overlay;
pm::ScanBoxEditor g_boxEditor;
pm::ScanBoxEditor g_wallBoxEditor;
pm::PrefireStatusOverlay g_statusOverlay;

// ---------------------------------------------------------------------------
// Wall Color Analyzer state. All screen sampling stays in this file.
// ---------------------------------------------------------------------------
static std::string WallHotkeyText()
{
    char buffer[64] = {};
    AuroraHotkeyLabelFor(buffer, sizeof(buffer), AuroraWallAnalyzerHotkey(), 0);
    return buffer[0] ? std::string(buffer) : std::string("F1");
}

const char* kWallPromptFirst = "Place a wall, put the box around the wall, then press F1 to scan.";
const char* kWallPromptFirstOk = "1/2 done. Now hit the wall 1 time.";
const char* kWallPromptSecond = "Hit the wall once, put the box around the wall, then press F1 to scan.";
const char* kWallPromptDone = "2/2 done. Wall detected.";
const char* kWallPromptFailed = "Not found. Move the box onto the wall and press F1 again.";
const char* kWallPromptAnalyzing = "Analyzing";

struct WallAnalyzerState
{
    bool open = false;
    bool boxShown = false;
    bool failed = false;
    bool escWasDown = false;
    int stage = 0;
    double scanStart = 0.0;
    RECT box{};
    bool boxValid = false;
    int patch[3][3][3] = {};
    bool hasDetail = false;
};
WallAnalyzerState g_wall;

struct WallDetection
{
    bool found = false;
    int slot = 0;
    int sampleX = 0;
    int sampleY = 0;
    int r = 0, g = 0, b = 0;
    int patch[3][3][3] = {};
};

// PixelMacro-style bar detector: finds the horizontal bar and samples the pixel
// at the fixed 3 px right, 3 px down offset from its top-left corner.
bool DetectWallInFrame(const std::uint8_t* pixels, int width, int height, int stride, WallDetection& out)
{
    out = WallDetection{};
    if (!pixels || width <= 0 || height <= 0 || stride < width * 4)
        return false;
    auto kindOf = [](int r, int g, int b) -> int {
        if (g >= 120 && g - r >= 40 && g - b >= 40) return 1;
        if (r >= 170 && g >= 70 && g <= 205 && r - g >= 45 && g - b >= 45 && r - b >= 110) return 2;
        return 0;
    };
    const int roiX0 = width * 2 / 100;
    const int roiX1 = std::max(roiX0 + 1, width * 98 / 100);
    const int roiY0 = height * 2 / 100;
    const int roiY1 = std::max(roiY0 + 1, height * 98 / 100);
    const int minRun = std::max(10, width / 24);
    const int maxBarH = std::clamp(height / 5, 12, 90);
    struct Bar { int kind = 0, left = 0, right = 0, top = 0, bottom = 0, lastRow = -1; int width() const { return right - left; } int height() const { return bottom - top; } };
    std::vector<Bar> bars;
    bars.reserve(24);
    for (int y = roiY0; y < roiY1; ++y)
    {
        const std::uint8_t* row = pixels + static_cast<size_t>(y) * static_cast<size_t>(stride);
        int x = roiX0;
        while (x < roiX1)
        {
            const std::uint8_t* p = row + static_cast<size_t>(x) * 4u;
            const int kind = kindOf(p[2], p[1], p[0]);
            if (kind == 0) { ++x; continue; }
            const int runStart = x;
            while (x < roiX1)
            {
                const std::uint8_t* q = row + static_cast<size_t>(x) * 4u;
                if (kindOf(q[2], q[1], q[0]) != kind) break;
                ++x;
            }
            const int runEnd = x;
            if (runEnd - runStart < minRun) continue;
            Bar* match = nullptr;
            for (Bar& bar : bars)
            {
                if (bar.kind != kind || bar.lastRow != y - 1) continue;
                if (bar.height() >= maxBarH) continue;
                if (std::abs(bar.left - runStart) > 6 || std::abs(bar.right - runEnd) > 8) continue;
                match = &bar;
                break;
            }
            if (match)
            {
                match->lastRow = y;
                match->bottom = y + 1;
            }
            else
            {
                Bar bar;
                bar.kind = kind; bar.left = runStart; bar.right = runEnd;
                bar.top = y; bar.bottom = y + 1; bar.lastRow = y;
                bars.push_back(bar);
            }
        }
    }
    const Bar* best = nullptr;
    long long bestArea = 0;
    for (const Bar& bar : bars)
    {
        const int w = bar.width();
        const int h = bar.height();
        if (h < 4) continue;
        if (w < minRun || w < h * 2) continue;
        if (w > (roiX1 - roiX0) * 95 / 100) continue;
        const long long area = static_cast<long long>(w) * h;
        if (area > bestArea) { bestArea = area; best = &bar; }
    }
    if (!best) return false;
    const int sx = best->left + 3;
    const int sy = best->top + 3;
    if (sx < 0 || sy < 0 || sx >= width || sy >= height) return false;
    const std::uint8_t* sample = pixels + static_cast<size_t>(sy) * static_cast<size_t>(stride) + static_cast<size_t>(sx) * 4u;
    out.found = true;
    out.slot = best->kind == 1 ? 0 : 1;
    out.sampleX = sx; out.sampleY = sy;
    out.r = sample[2]; out.g = sample[1]; out.b = sample[0];
    for (int dy = -1; dy <= 1; ++dy)
    {
        for (int dx = -1; dx <= 1; ++dx)
        {
            const int px = std::clamp(sx + dx, 0, width - 1);
            const int py = std::clamp(sy + dy, 0, height - 1);
            const std::uint8_t* c = pixels + static_cast<size_t>(py) * static_cast<size_t>(stride) + static_cast<size_t>(px) * 4u;
            out.patch[dy + 1][dx + 1][0] = c[2];
            out.patch[dy + 1][dx + 1][1] = c[1];
            out.patch[dy + 1][dx + 1][2] = c[0];
        }
    }
    return true;
}

std::vector<std::uint8_t> MakeTestWallFrame(int kind, int& width, int& height)
{
    width = 420; height = 300;
    std::vector<std::uint8_t> pixels(static_cast<size_t>(width) * height * 4, 0);
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
        {
            std::uint8_t* p = &pixels[(static_cast<size_t>(y) * width + x) * 4];
            // wall background: neutral grey-brown
            p[0] = 40; p[1] = 46; p[2] = 52; p[3] = 255;
        }
    if (kind == 1 || kind == 2)
    {
        const int left = 90, top = 110, w = 240, h = 14;
        for (int y = top; y < top + h; ++y)
        {
            for (int x = left; x < left + w; ++x)
            {
                std::uint8_t* p = &pixels[(static_cast<size_t>(y) * width + x) * 4];
                if (kind == 1) { p[0] = 60; p[1] = 210; p[2] = 90; }
                else { p[0] = 30; p[1] = 130; p[2] = 230; }
                p[3] = 255;
            }
        }
    }
    return pixels;
}

std::wstring WallHotkeyName(int vk)
{
    if (vk == VK_F1) return L"F1";
    return L"Key";
}

void EndWallBox()
{
    if (g_wallBoxEditor.Active())
    {
        g_wall.box = g_wallBoxEditor.Box();
        g_wall.boxValid = true;
        g_wallBoxEditor.End();
    }
    g_wall.boxShown = false;
}

RECT SelectedMonitorRect();
void BeginWallBox()
{
    if (!g_wall.boxValid)
    {
        const RECT monitor = SelectedMonitorRect();
        const int vw = std::max(1, static_cast<int>(monitor.right - monitor.left));
        const int vh = std::max(1, static_cast<int>(monitor.bottom - monitor.top));
        const int w = std::min(380, vw);
        const int h = std::min(300, vh);
        g_wall.box = RECT{ monitor.left + (vw - w) / 2, monitor.top + (vh - h) / 2,
            monitor.left + (vw - w) / 2 + w, monitor.top + (vh - h) / 2 + h };
        g_wall.boxValid = true;
    }
    int ar = 255, ag = 232, ab = 196;
    AuroraAccentColorBytes(ar, ag, ab);
    g_wallBoxEditor.SetAccentColor(RGB(ar, ag, ab));
    g_wallBoxEditor.Begin(g_wall.box, SelectedMonitorRect());
    g_wall.boxShown = true;
}

bool RunWallScan(WallDetection& out)
{
    RECT box = g_wallBoxEditor.Active() ? g_wallBoxEditor.Box() : g_wall.box;
    const int w = std::max(1, static_cast<int>(box.right - box.left));
    const int h = std::max(1, static_cast<int>(box.bottom - box.top));
    std::vector<std::uint8_t> pixels(static_cast<size_t>(w) * static_cast<size_t>(h) * 4u, 0);
    std::string error;
    if (!pm::CaptureDesktopSnapshot(box.left, box.top, w, h, pixels.data(), w * 4, error))
        return false;
    return DetectWallInFrame(pixels.data(), w, h, w * 4, out);
}

RECT g_boxEditOriginal{};
pm::KeyRecorder g_recorder;
HWND g_owner = nullptr;
bool g_started = false;
bool g_overlayReady = false;
bool g_pauseWhenMenuOpen = true;
int g_recordSlot = -1;
int g_monitorIndex = 0;
std::string g_notice;

BOOL CALLBACK CollectMonitorRect(HMONITOR monitor, HDC, LPRECT, LPARAM data)
{
    auto* rects = reinterpret_cast<std::vector<RECT>*>(data);
    MONITORINFO info = { sizeof(info) };
    if (::GetMonitorInfoW(monitor, &info))
        rects->push_back(info.rcMonitor);
    return TRUE;
}

std::vector<RECT> MonitorRects()
{
    std::vector<RECT> rects;
    ::EnumDisplayMonitors(nullptr, nullptr, CollectMonitorRect, reinterpret_cast<LPARAM>(&rects));
    if (rects.empty())
        rects.push_back(RECT{ 0, 0, ::GetSystemMetrics(SM_CXSCREEN), ::GetSystemMetrics(SM_CYSCREEN) });
    return rects;
}

RECT SelectedMonitorRect()
{
    const std::vector<RECT> rects = MonitorRects();
    const int index = std::clamp(g_monitorIndex, 0, static_cast<int>(rects.size()) - 1);
    return rects[static_cast<size_t>(index)];
}

void ApplyConfig()
{
    pm::ClampConfig(g_config);
    g_engine.SetConfig(g_config);
}

void StoreBoxNorm(const RECT& box, const RECT& monitor)
{
    const double width = std::max(1.0, static_cast<double>(monitor.right - monitor.left));
    const double height = std::max(1.0, static_cast<double>(monitor.bottom - monitor.top));
    g_config.boxNorm[0] = std::clamp((static_cast<double>(box.left) - monitor.left) / width, 0.0, 1.0);
    g_config.boxNorm[1] = std::clamp((static_cast<double>(box.top) - monitor.top) / height, 0.0, 1.0);
    g_config.boxNorm[2] = std::clamp((static_cast<double>(box.right) - monitor.left) / width, 0.0, 1.0);
    g_config.boxNorm[3] = std::clamp((static_cast<double>(box.bottom) - monitor.top) / height, 0.0, 1.0);
    g_config.boxNormValid = true;
}

void ApplyNormalizedBox()
{
    if (!g_config.boxNormValid)
        return;
    const RECT monitor = SelectedMonitorRect();
    const double width = std::max(1.0, static_cast<double>(monitor.right - monitor.left));
    const double height = std::max(1.0, static_cast<double>(monitor.bottom - monitor.top));
    const double saved[4] = { g_config.boxNorm[0], g_config.boxNorm[1],
        g_config.boxNorm[2], g_config.boxNorm[3] };
    const double left = std::clamp(saved[0], 0.0, 1.0);
    const double top = std::clamp(saved[1], 0.0, 1.0);
    const double right = std::clamp(saved[2], 0.0, 1.0);
    const double bottom = std::clamp(saved[3], 0.0, 1.0);
    const int boxLeft = monitor.left + static_cast<int>(std::lround(left * width));
    const int boxTop = monitor.top + static_cast<int>(std::lround(top * height));
    const int boxRight = std::max(boxLeft + 1,
        static_cast<int>(monitor.left) + static_cast<int>(std::lround(right * width)));
    const int boxBottom = std::max(boxTop + 1,
        static_cast<int>(monitor.top) + static_cast<int>(std::lround(bottom * height)));
    AuroraPrefireSetBox(boxLeft, boxTop, boxRight, boxBottom);
    for (int i = 0; i < 4; ++i)
        g_config.boxNorm[i] = saved[i];
    g_config.boxNormValid = true;
}

void RestoreOverlay()
{
    if (g_overlayReady)
    {
        g_overlay.SetVisible(g_config.drawBox);
        if (g_config.drawBox)
            g_overlay.Update(g_config.box);
    }
}

} // namespace

void AuroraPrefireStart(HWND owner)
{
    if (g_started)
        return;
    g_owner = owner;
    if (g_config.boxNormValid)
        ApplyNormalizedBox();
    ApplyConfig();
    g_engine.Start(owner);
    g_overlayReady = g_overlay.Initialize(GetModuleHandleW(nullptr));
    if (g_overlayReady)
    {
        g_overlay.SetVisible(g_config.drawBox);
        if (g_config.drawBox)
            g_overlay.Update(g_config.box);
    }
    g_statusOverlay.Initialize(GetModuleHandleW(nullptr));
    g_statusOverlay.SetPosition(g_config.overlayStatusX, g_config.overlayStatusY);
    g_statusOverlay.SetLocked(g_config.overlayStatusLocked);
    g_statusOverlay.SetVisible(g_config.overlayStatusEnabled);
    g_started = true;
}

void AuroraPrefireStop()
{
    g_recorder.Cancel();
    g_recordSlot = -1;
    g_engine.Stop();
    if (g_overlayReady)
    {
        g_overlay.Shutdown();
        g_overlayReady = false;
        g_statusOverlay.Shutdown();
    }
    g_started = false;
    g_owner = nullptr;
}

void AuroraPrefireSetEnabled(bool enabled)
{
    if (enabled && AuroraHotkeysSuspended())
    {
        g_notice = "Hotkeys are suspended.";
        return;
    }
    if (enabled && (!g_config.target[0].set || !g_config.target[1].set))
    {
        g_notice = "Run the Wall Color Analyzer before arming.";
        return;
    }
    if (enabled)
        g_notice.clear();
    const bool wasEnabled = g_engine.Enabled();
    g_engine.SetEnabled(enabled);
    if (wasEnabled != g_engine.Enabled())
        AuroraAudioCue(AuroraSoundFeaturePrefire, g_engine.Enabled());
}

void AuroraPrefireToggleEnabled()
{
    AuroraPrefireSetEnabled(!g_engine.Enabled());
}

bool AuroraPrefireEnabled()
{
    return g_engine.Enabled();
}

bool AuroraPrefireTestFire(std::string& error)
{
    return g_engine.FireForSelfTest(error);
}

unsigned long long AuroraPrefireActionCount()
{
    return g_engine.ActionCount();
}

AuroraPrefireSettings AuroraPrefireGetSettings()
{
    AuroraPrefireSettings settings;
    settings.tolerance = g_config.tolerance;
    settings.missFrames = g_config.missThreshold;
    settings.missFramesEnabled = g_config.missThresholdEnabled;
    settings.triggerToggleMode = g_config.triggerToggleMode;
    settings.monitorIndex = g_monitorIndex;
    settings.delayMs = g_config.triggerDelayMs;
    settings.cooldownMs = g_config.cooldownMs;
    settings.scanRateMs = g_config.scanRateMs;
    settings.clickKey = static_cast<int>(g_config.clickKey);
    settings.comboKey = static_cast<int>(g_config.comboKey);
    settings.buildHoldKey = static_cast<int>(g_config.buildHoldKey);
    settings.wallKey = static_cast<int>(g_config.wallKey);
    settings.pumpKey = static_cast<int>(g_config.pumpKey);
    settings.pressPumpAtEnd = g_config.pressPumpAtEnd;
    settings.pumpDelayMs = g_config.pumpDelayMs;
    settings.wallDelayMs = g_config.wallDelayMs;
    settings.toggleShootOnce = g_config.toggleShootOnce;
    settings.boxLeft = static_cast<int>(g_config.box.left);
    settings.boxTop = static_cast<int>(g_config.box.top);
    settings.boxRight = static_cast<int>(g_config.box.right);
    settings.boxBottom = static_cast<int>(g_config.box.bottom);
    settings.drawBox = g_config.drawBox;
    settings.overlayStatusEnabled = g_config.overlayStatusEnabled;
    settings.overlayStatusLocked = g_config.overlayStatusLocked;
    settings.overlayStatusX = g_config.overlayStatusX;
    settings.overlayStatusY = g_config.overlayStatusY;
    settings.boxNormLeft = g_config.boxNorm[0];
    settings.boxNormTop = g_config.boxNorm[1];
    settings.boxNormRight = g_config.boxNorm[2];
    settings.boxNormBottom = g_config.boxNorm[3];
    settings.boxNormValid = g_config.boxNormValid;
    for (int slot = 0; slot < 2; ++slot)
    {
        settings.targetSet[slot] = g_config.target[slot].set;
        settings.targetR[slot] = g_config.target[slot].r;
        settings.targetG[slot] = g_config.target[slot].g;
        settings.targetB[slot] = g_config.target[slot].b;
    }
    return settings;
}

AuroraPrefireStatus AuroraPrefireGetStatus()
{
    const pm::EngineStatus engine = g_engine.Status();
    AuroraPrefireStatus status;
    status.enabled = g_engine.Enabled();
    status.scanning = engine.scanning;
    status.waitingForTrigger = engine.waitingForTrigger;
    status.scanHz = engine.scanHz;
    status.lastTriggerKind = static_cast<int>(engine.lastTriggerKind);
    status.secondsSinceLastTrigger = engine.secondsSinceLastTrigger;
    status.captureError = engine.captureError;
    status.inputError = engine.inputError;
    status.menuOpen = g_owner && IsWindowVisible(g_owner) && !IsIconic(g_owner);
    status.pausedByMenu = status.menuOpen && g_pauseWhenMenuOpen && status.enabled;
    status.clickHeld = pm::IsTriggerKeyDown(g_config.clickKey);
    status.comboHeld = pm::IsTriggerKeyDown(g_config.comboKey);
    return status;
}

void AuroraPrefireSetTargetColor(int slot, int r, int g, int b)
{
    if (slot < 0 || slot > 1)
        return;
    g_config.target[slot].r = static_cast<std::uint8_t>(std::clamp(r, 0, 255));
    g_config.target[slot].g = static_cast<std::uint8_t>(std::clamp(g, 0, 255));
    g_config.target[slot].b = static_cast<std::uint8_t>(std::clamp(b, 0, 255));
    g_config.target[slot].set = true;
    ApplyConfig();
}

void AuroraPrefireSetTargetKey(int slot, int vk)
{
    if (slot < 0 || slot > 1)
        return;
    if (vk != 0 && !pm::IsBindableTriggerKey(static_cast<UINT>(vk)))
        return;
    if (slot == 0)
        g_config.clickKey = static_cast<UINT>(vk);
    else
        g_config.comboKey = static_cast<UINT>(vk);
    ApplyConfig();
}

void AuroraPrefireSetTolerance(int tolerance)
{
    g_config.tolerance = tolerance;
    ApplyConfig();
}

void AuroraPrefireSetMissFrames(int frames)
{
    g_config.missThreshold = frames;
    ApplyConfig();
}

void AuroraPrefireSetMissFramesEnabled(bool enabled)
{
    g_config.missThresholdEnabled = enabled;
    ApplyConfig();
}

void AuroraPrefireSetTriggerToggleMode(bool enabled)
{
    g_config.triggerToggleMode = enabled;
    ApplyConfig();
}

void AuroraPrefireSetToggleShootOnce(bool enabled)
{
    g_config.toggleShootOnce = enabled;
    ApplyConfig();
}

void AuroraPrefireSetPressPumpAtEnd(bool enabled)
{
    g_config.pressPumpAtEnd = enabled;
    ApplyConfig();
}

void AuroraPrefireSetPumpDelayMs(int milliseconds)
{
    g_config.pumpDelayMs = std::clamp(milliseconds, 0, 250);
    ApplyConfig();
}

void AuroraPrefireSetWallDelayMs(int milliseconds)
{
    g_config.wallDelayMs = std::clamp(milliseconds, 0, 100);
    ApplyConfig();
}

void AuroraPrefireSetMacroBindings(int buildHoldKey, int wallKey, int pumpKey)
{
    // Keybinds store mouse buttons as 1001-1005; the input layer works with
    // Windows virtual keys, so convert them here before handing them over.
    auto toVirtualKey = [](int code) -> UINT
    {
        if (code >= 1001 && code <= 1005)
        {
            static const UINT mouseKeys[5] = { VK_LBUTTON, VK_RBUTTON, VK_MBUTTON,
                VK_XBUTTON1, VK_XBUTTON2 };
            return mouseKeys[code - 1001];
        }
        if (code >= 1006 && code <= 1007)
            return 0; // Wheel notches cannot be held or tapped as a bind.
        return code >= 0 && code <= 255 ? static_cast<UINT>(code) : 0;
    };
    const UINT build = toVirtualKey(buildHoldKey);
    const UINT wall = toVirtualKey(wallKey);
    const UINT pump = toVirtualKey(pumpKey);
    if (g_config.buildHoldKey == build && g_config.wallKey == wall
        && g_config.pumpKey == pump)
        return;
    g_config.buildHoldKey = build;
    g_config.wallKey = wall;
    g_config.pumpKey = pump;
    ApplyConfig();
}

void AuroraPrefireSetDelayMs(int delayMs)
{
    g_config.triggerDelayMs = delayMs;
    ApplyConfig();
}

void AuroraPrefireSetCooldownMs(int cooldownMs)
{
    g_config.cooldownMs = cooldownMs;
    ApplyConfig();
}

void AuroraPrefireSetScanRateMs(int scanRateMs)
{
    g_config.scanRateMs = scanRateMs;
    ApplyConfig();
}

void AuroraPrefireSetBox(int left, int top, int right, int bottom)
{
    const RECT monitor = SelectedMonitorRect();
    const int width = std::clamp(right - left, 1, std::max(1, static_cast<int>(monitor.right - monitor.left)));
    const int height = std::clamp(bottom - top, 1, std::max(1, static_cast<int>(monitor.bottom - monitor.top)));
    left = std::clamp(left, static_cast<int>(monitor.left), static_cast<int>(monitor.right) - width);
    top = std::clamp(top, static_cast<int>(monitor.top), static_cast<int>(monitor.bottom) - height);
    right = left + width;
    bottom = top + height;
    const RECT previous = g_config.box;
    g_config.box = RECT{left, top, right, bottom};
    StoreBoxNorm(g_config.box, monitor);
    ApplyConfig();
    if (previous.left != g_config.box.left || previous.top != g_config.box.top
        || previous.right != g_config.box.right || previous.bottom != g_config.box.bottom)
    {
        g_engine.RequestReinit();
        if (g_overlayReady && g_config.drawBox)
            g_overlay.Update(g_config.box);
    }
}

void AuroraPrefireSetBoxNormalized(double left, double top, double right, double bottom)
{
    if (!std::isfinite(left) || !std::isfinite(top) || !std::isfinite(right) || !std::isfinite(bottom))
        return;
    left = std::clamp(left, 0.0, 1.0);
    top = std::clamp(top, 0.0, 1.0);
    right = std::clamp(right, 0.0, 1.0);
    bottom = std::clamp(bottom, 0.0, 1.0);
    const double kMinSpan = 0.002;
    if (right - left < kMinSpan)
    {
        right = std::min(1.0, left + kMinSpan);
        left = std::max(0.0, right - kMinSpan);
    }
    if (bottom - top < kMinSpan)
    {
        bottom = std::min(1.0, top + kMinSpan);
        top = std::max(0.0, bottom - kMinSpan);
    }
    const RECT monitor = SelectedMonitorRect();
    const double width = std::max(1.0, static_cast<double>(monitor.right - monitor.left));
    const double height = std::max(1.0, static_cast<double>(monitor.bottom - monitor.top));
    const int boxLeft = monitor.left + static_cast<int>(std::lround(left * width));
    const int boxTop = monitor.top + static_cast<int>(std::lround(top * height));
    const int boxRight = std::max(boxLeft + 1,
        static_cast<int>(monitor.left) + static_cast<int>(std::lround(right * width)));
    const int boxBottom = std::max(boxTop + 1,
        static_cast<int>(monitor.top) + static_cast<int>(std::lround(bottom * height)));
    AuroraPrefireSetBox(boxLeft, boxTop, boxRight, boxBottom);
    g_config.boxNorm[0] = left;
    g_config.boxNorm[1] = top;
    g_config.boxNorm[2] = right;
    g_config.boxNorm[3] = bottom;
    g_config.boxNormValid = true;
}

void AuroraPrefireSetOverlayEnabled(bool enabled)
{
    g_config.overlayStatusEnabled = enabled;
    g_statusOverlay.SetVisible(enabled);
}

bool AuroraPrefireOverlayEnabled()
{
    return g_config.overlayStatusEnabled;
}

void AuroraPrefireSetOverlayLocked(bool locked)
{
    g_config.overlayStatusLocked = locked;
    g_statusOverlay.SetLocked(locked);
}

void AuroraPrefireOverlayTick()
{
    if (!g_started)
        return;
    const AuroraPrefireStatus status = AuroraPrefireGetStatus();
    int accentR = 255, accentG = 255, accentB = 255;
    AuroraAccentColorBytes(accentR, accentG, accentB);
    const COLORREF accentRef = RGB(accentR, accentG, accentB);
    // Scan box: red normally, green while a trigger is held and scanning.
    const COLORREF boxRef = status.enabled && status.scanning ? RGB(70, 215, 120) : RGB(230, 76, 70);
    g_overlay.SetColor(boxRef);
    g_boxEditor.SetAccentColor(boxRef);
    if (!status.enabled)
        g_statusOverlay.SetStatus(L"Prefire Off", RGB(110, 110, 120));
    else if (!status.captureError.empty() || !status.inputError.empty())
        g_statusOverlay.SetStatus(L"Prefire Error", RGB(210, 210, 214));
    else if (status.pausedByMenu)
        g_statusOverlay.SetStatus(L"Prefire Paused", RGB(176, 176, 182));
    else if (status.scanning)
        g_statusOverlay.SetStatus(L"Prefire Scanning", RGB(70, 215, 120));
    else
        g_statusOverlay.SetStatus(L"Prefire Armed", boxRef);
    if (g_statusOverlay.ConsumeMoved())
    {
        const POINT position = g_statusOverlay.Position();
        g_config.overlayStatusX = position.x;
        g_config.overlayStatusY = position.y;
        AuroraRequestConfigSave();
    }
}

void AuroraPrefireSetDrawBox(bool drawBox)
{
    g_config.drawBox = drawBox;
    if (g_overlayReady)
    {
        g_overlay.SetVisible(drawBox);
        if (drawBox)
            g_overlay.Update(g_config.box);
    }
}

void AuroraPrefireToggleDrawBox()
{
    AuroraPrefireSetDrawBox(!g_config.drawBox);
}

bool AuroraPrefireDrawBox()
{
    return g_config.drawBox;
}

void AuroraPrefireBeginBoxEdit()
{
    if (g_boxEditor.Active())
        return;
    int accentR = 255, accentG = 255, accentB = 255;
    AuroraAccentColorBytes(accentR, accentG, accentB);
    g_boxEditor.SetAccentColor(RGB(accentR, accentG, accentB));
    g_boxEditOriginal = g_config.box;
    g_boxEditor.Begin(g_config.box, SelectedMonitorRect());
}

int AuroraPrefirePollBoxEdit()
{
    if (!g_boxEditor.Active())
        return 0;
    g_boxEditor.Poll();
    if (GetAsyncKeyState(VK_RETURN) & 0x8000)
    {
        const RECT edited = g_boxEditor.Box();
        g_boxEditor.End();
        AuroraPrefireSetBox(edited.left, edited.top, edited.right, edited.bottom);
        AuroraRequestConfigSave();
        return 1;
    }
    if (GetAsyncKeyState(VK_ESCAPE) & 0x8000)
    {
        g_boxEditor.End();
        AuroraPrefireSetBox(g_boxEditOriginal.left, g_boxEditOriginal.top,
            g_boxEditOriginal.right, g_boxEditOriginal.bottom);
        return 2;
    }
    return 0;
}

void AuroraPrefireResetBox()
{
    const RECT monitor = SelectedMonitorRect();
    const int vx = monitor.left;
    const int vy = monitor.top;
    const int vw = std::max(1, static_cast<int>(monitor.right - monitor.left));
    const int vh = std::max(1, static_cast<int>(monitor.bottom - monitor.top));
    int width = std::min(500, vw);
    int height = std::min(380, vh);
    const int left = vx + (vw - width) / 2;
    const int top = vy + (vh - height) / 2;
    AuroraPrefireSetBox(left, top, left + width, top + height);
}

int AuroraPrefireMonitorCount()
{
    return static_cast<int>(MonitorRects().size());
}

bool AuroraPrefireMonitorRect(int index, RECT& out)
{
    const std::vector<RECT> rects = MonitorRects();
    if (index < 0 || index >= static_cast<int>(rects.size()))
        return false;
    out = rects[static_cast<size_t>(index)];
    return true;
}

int AuroraPrefireMonitorIndex()
{
    const int count = static_cast<int>(MonitorRects().size());
    return std::clamp(g_monitorIndex, 0, std::max(0, count - 1));
}

void AuroraPrefireSetMonitorIndex(int index)
{
    const int count = static_cast<int>(MonitorRects().size());
    const int next = std::clamp(index, 0, std::max(0, count - 1));
    if (next == g_monitorIndex)
        return;
    g_monitorIndex = next;
    if (g_config.boxNormValid)
    {
        ApplyNormalizedBox();
        return;
    }
    const RECT monitor = SelectedMonitorRect();
    const int width = std::min(static_cast<int>(g_config.box.right - g_config.box.left),
        std::max(1, static_cast<int>(monitor.right - monitor.left)));
    const int height = std::min(static_cast<int>(g_config.box.bottom - g_config.box.top),
        std::max(1, static_cast<int>(monitor.bottom - monitor.top)));
    const int left = monitor.left + (static_cast<int>(monitor.right - monitor.left) - width) / 2;
    const int top = monitor.top + (static_cast<int>(monitor.bottom - monitor.top) - height) / 2;
    AuroraPrefireSetBox(left, top, left + width, top + height);
}

void AuroraPrefireSetPauseWhenMenuOpen(bool pause)
{
    g_pauseWhenMenuOpen = pause;
    g_engine.SetPauseWhenMenuOpen(pause);
}

bool AuroraPrefirePausedByMenu()
{
    return g_engine.Enabled() && g_pauseWhenMenuOpen && g_owner
        && IsWindowVisible(g_owner) && !IsIconic(g_owner);
}

// ---------------------------------------------------------------------------
// Wall Color Analyzer public flow
// ---------------------------------------------------------------------------
void AuroraPrefireWake()
{
    g_engine.RequestReinit();
}

void AuroraPrefireWallOnHotkey()
{
    if (g_wall.stage == 2 || g_wall.stage == 5)
        return;
    if (!g_wall.open)
    {
        g_wall.open = true;
        g_wall.failed = false;
        if (g_wall.stage == 3)
        {
            g_wall.stage = 4;
            BeginWallBox();
        }
        else
        {
            g_wall.stage = 1;
            BeginWallBox();
        }
        return;
    }
    if (g_wall.stage == 1 || g_wall.stage == 4)
    {
        g_wall.failed = false;
        g_wall.scanStart = static_cast<double>(::GetTickCount64()) / 1000.0;
        g_wall.stage = g_wall.stage == 1 ? 2 : 5;
        return;
    }
    if (g_wall.stage == 3)
    {
        g_wall.stage = 4;
        g_wall.failed = false;
        BeginWallBox();
        return;
    }
    if (g_wall.stage == 6)
    {
        g_wall.stage = 1;
        g_wall.failed = false;
        BeginWallBox();
    }
}

void AuroraPrefireWallScan()
{
    if (!g_wall.open)
    {
        AuroraPrefireWallOnHotkey();
        return;
    }
    if (g_wall.stage == 1 || g_wall.stage == 4 || g_wall.stage == 3 || g_wall.stage == 6)
        AuroraPrefireWallOnHotkey();
}

void AuroraPrefireWallClose()
{
    EndWallBox();
    if (g_wall.stage == 2)
        g_wall.stage = 1;
    else if (g_wall.stage == 5)
        g_wall.stage = 4;
    g_wall.open = false;
    g_wall.failed = false;
}

void FinishWallScan()
{
    const bool second = g_wall.stage == 5;
    WallDetection found;
    const bool ok = RunWallScan(found);
    if (!ok)
    {
        g_wall.failed = true;
        g_wall.stage = second ? 4 : 1;
        return;
    }
    g_wall.failed = false;
    for (int y = 0; y < 3; ++y)
        for (int x = 0; x < 3; ++x)
            for (int c = 0; c < 3; ++c)
                g_wall.patch[y][x][c] = found.patch[y][x][c];
    g_wall.hasDetail = true;
    if (!second)
    {
        AuroraPrefireSetTargetColor(0, found.r, found.g, found.b);
        g_wall.box = g_wallBoxEditor.Active() ? g_wallBoxEditor.Box() : g_wall.box;
        EndWallBox();
        g_wall.stage = 3;
    }
    else
    {
        AuroraPrefireSetTargetColor(1, found.r, found.g, found.b);
        EndWallBox();
        g_wall.stage = 6;
        ApplyConfig();
        AuroraRequestConfigSave();
    }
}

void AuroraPrefireWallTick()
{
    if (g_wall.boxShown && g_wallBoxEditor.Active())
    {
        g_wallBoxEditor.Poll();
        g_wall.box = g_wallBoxEditor.Box();
    }
    const bool escDown = (::GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0;
    if (g_wall.open && escDown && !g_wall.escWasDown)
    {
        g_wall.escWasDown = true;
        AuroraPrefireWallClose();
        return;
    }
    g_wall.escWasDown = escDown;
    if (!g_wall.open || (g_wall.stage != 2 && g_wall.stage != 5))
        return;
    const double now = static_cast<double>(::GetTickCount64()) / 1000.0;
    if (now - g_wall.scanStart >= 0.45)
        FinishWallScan();
}

AuroraWallAnalyzerView AuroraPrefireWallGetView()
{
    AuroraWallAnalyzerView view;
    view.open = g_wall.open;
    view.scanning = g_wall.stage == 2 || g_wall.stage == 5;
    view.boxShown = g_wall.boxShown;
    view.stage = g_wall.stage;
    view.failed = g_wall.failed;
    view.hasDetail = g_wall.hasDetail;
    view.offsetX = 3;
    view.offsetY = 3;
    for (int y = 0; y < 3; ++y)
        for (int x = 0; x < 3; ++x)
            for (int c = 0; c < 3; ++c)
                view.patch[y][x][c] = g_wall.patch[y][x][c];
    view.wallDetected = g_config.target[0].set && g_config.target[1].set;
    if (g_wall.failed)
        view.prompt = "Not found. Move the box onto the wall and press " + WallHotkeyText() + " again.";
    else if (g_wall.stage == 1)
        view.prompt = "Place a wall, put the box around the wall, then press " + WallHotkeyText() + " to scan.";
    else if (g_wall.stage == 2 || g_wall.stage == 5)
        view.prompt = kWallPromptAnalyzing;
    else if (g_wall.stage == 3)
        view.prompt = kWallPromptFirstOk;
    else if (g_wall.stage == 4)
        view.prompt = "Hit the wall once, put the box around the wall, then press " + WallHotkeyText() + " to scan.";
    else if (g_wall.stage == 6)
        view.prompt = kWallPromptDone;
    return view;
}

void AuroraPrefireWallCaptureState(int scene)
{
    // CI screenshot helper: deterministic analyzer states, no capture needed.
    EndWallBox();
    g_wall.open = true;
    g_wall.failed = false;
    g_wall.boxShown = false;
    for (int y = 0; y < 3; ++y)
        for (int x = 0; x < 3; ++x)
            for (int c = 0; c < 3; ++c)
                g_wall.patch[y][x][c] = 80 + x * 10 + y * 6 + c * 4;
    g_wall.hasDetail = scene >= 3;
    if (scene == 1) g_wall.stage = 1;
    else if (scene == 2) g_wall.stage = 2;
    else if (scene == 3) g_wall.stage = 3;
    else if (scene == 4) g_wall.stage = 4;
    else if (scene == 5) g_wall.stage = 5;
    else g_wall.stage = 6;
    if (scene == 2 || scene == 5)
    {
        // Hold the Analyzing frame for the screenshot.
        g_wall.scanStart = static_cast<double>(::GetTickCount64()) / 1000.0 + 1000.0;
    }
    if (scene == 6)
    {
        AuroraPrefireSetTargetColor(0, 180, 150, 120);
        AuroraPrefireSetTargetColor(1, 150, 120, 96);
        ApplyConfig();
    }
    if (scene == 1 || scene == 2 || scene == 4 || scene == 5)
        BeginWallBox();
}

bool AuroraPrefireTestWallDetection(int kind, int& outSlot, int& r, int& g, int& b)
{
    int w = 0, h = 0;
    std::vector<std::uint8_t> pixels = MakeTestWallFrame(kind, w, h);
    WallDetection d;
    const bool ok = DetectWallInFrame(pixels.data(), w, h, w * 4, d);
    outSlot = d.slot;
    r = d.r; g = d.g; b = d.b;
    return ok;
}

std::string AuroraPrefireKeyName(int vk)
{
    return pm::VirtualKeyName(static_cast<UINT>(vk));
}

bool AuroraPrefirePickTargetColor(int slot)
{
    if (slot < 0 || slot > 1 || !g_owner)
        return false;

    const bool wasEnabled = g_engine.Enabled();
    const bool ownerVisible = IsWindowVisible(g_owner) != FALSE;

    g_recorder.Cancel();
    g_recordSlot = -1;
    g_engine.SetEnabled(false);
    g_engine.Stop();
    if (g_overlayReady)
        g_overlay.SetVisible(false);
    if (ownerVisible)
        ShowWindow(g_owner, SW_HIDE);
    DwmFlush();
    Sleep(90);

    pm::TargetColor color;
    std::string error;
    const bool picked = pm::PickScreenColor(GetModuleHandleW(nullptr), slot, color, error);

    if (ownerVisible)
    {
        ShowWindow(g_owner, SW_SHOW);
        SetForegroundWindow(g_owner);
        SetFocus(g_owner);
    }
    RestoreOverlay();

    if (picked)
    {
        g_config.target[slot] = color;
        g_notice.clear();
    }
    else if (!error.empty())
    {
        g_notice = error;
    }

    ApplyConfig();
    g_engine.Start(g_owner);
    if (wasEnabled)
        g_engine.SetEnabled(true);
    return picked;
}

bool AuroraPrefireKeyRecording()
{
    return g_recorder.Active();
}

int AuroraPrefireRecordingSlot()
{
    return g_recordSlot;
}

void AuroraPrefireBeginKeyRecording(int slot)
{
    if (slot < 0 || slot > 1 || !g_owner)
        return;
    g_recordSlot = slot;
    g_recorder.Begin(g_owner);
}

void AuroraPrefireCancelKeyRecording()
{
    g_recorder.Cancel();
    g_recordSlot = -1;
}

void AuroraPrefirePollKeyRecording()
{
    if (!g_recorder.Active())
        return;
    const UINT captured = g_recorder.Poll();
    if (g_recorder.UnbindPending())
        g_notice = "Press Esc again to unbind.";
    if (g_recorder.ConsumeUnbind())
    {
        if (g_recordSlot == 0)
            g_config.clickKey = 0;
        else if (g_recordSlot == 1)
            g_config.comboKey = 0;
        ApplyConfig();
        AuroraRequestConfigSave();
        g_notice = "Trigger unbound.";
        g_recordSlot = -1;
        return;
    }
    if (captured != 0 && g_recordSlot >= 0 && g_recordSlot <= 1)
    {
        AuroraClearHotkeyConflicts(static_cast<int>(captured), AuroraHotkeyKindNone, -1);
        if (g_recordSlot == 0)
            g_config.clickKey = captured;
        else
            g_config.comboKey = captured;
        ApplyConfig();
        AuroraRequestConfigSave();
    }
    if (!g_recorder.Active())
        g_recordSlot = -1;
}

std::string AuroraPrefireNotice()
{
    return g_notice;
}
