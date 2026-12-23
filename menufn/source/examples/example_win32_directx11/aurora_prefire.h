#pragma once

#include <windows.h>
#include <string>

struct AuroraPrefireSettings
{
    bool targetSet[2] = {};
    int targetR[2] = {};
    int targetG[2] = {};
    int targetB[2] = {};
    int tolerance = 15;
    int missFrames = 2;
    bool missFramesEnabled = true;
    bool triggerToggleMode = false;
    int monitorIndex = 0;
    int delayMs = 0;
    int cooldownMs = 300;
    int scanRateMs = 1;
    int clickKey = VK_LSHIFT;
    int comboKey = VK_LMENU;
    int buildHoldKey = 0;
    int wallKey = 0;
    int pumpKey = 0;
    bool pressPumpAtEnd = false;
    int pumpDelayMs = 0;
    int wallDelayMs = 0;
    bool toggleShootOnce = false;
    int boxLeft = 710;
    int boxTop = 350;
    int boxRight = 1210;
    int boxBottom = 730;
    bool drawBox = false;
    bool overlayStatusEnabled = false;
    bool overlayStatusLocked = true;
    int overlayStatusX = 40;
    int overlayStatusY = 140;
    double boxNormLeft = 0.0;
    double boxNormTop = 0.0;
    double boxNormRight = 0.0;
    double boxNormBottom = 0.0;
    bool boxNormValid = false;
};

struct AuroraPrefireStatus
{
    bool enabled = false;
    bool scanning = false;
    bool waitingForTrigger = false;
    bool menuOpen = false;
    bool pausedByMenu = false;
    bool clickHeld = false;
    bool comboHeld = false;
    float scanHz = 0.f;
    int lastTriggerKind = 0;
    double secondsSinceLastTrigger = -1.0;
    std::string captureError;
    std::string inputError;
};

void AuroraPrefireStart(HWND owner);
void AuroraPrefireStop();

void AuroraPrefireSetEnabled(bool enabled);
void AuroraPrefireToggleEnabled();
bool AuroraPrefireEnabled();

AuroraPrefireSettings AuroraPrefireGetSettings();
AuroraPrefireStatus AuroraPrefireGetStatus();

// Self-test support: fire once through the engine output path and count output
// events Windows accepted through SendInput.
bool AuroraPrefireTestFire(std::string& error);
unsigned long long AuroraPrefireActionCount();

void AuroraPrefireSetTargetColor(int slot, int r, int g, int b);
void AuroraPrefireSetTargetKey(int slot, int vk);
void AuroraPrefireSetTolerance(int tolerance);
void AuroraPrefireSetMissFrames(int frames);
void AuroraPrefireSetMissFramesEnabled(bool enabled);
void AuroraPrefireSetTriggerToggleMode(bool enabled);
void AuroraPrefireSetToggleShootOnce(bool enabled);
void AuroraPrefireSetPressPumpAtEnd(bool enabled);
void AuroraPrefireSetPumpDelayMs(int milliseconds);
void AuroraPrefireSetWallDelayMs(int milliseconds);
void AuroraPrefireSetMacroBindings(int buildHoldKey, int wallKey, int pumpKey);
void AuroraPrefireSetDelayMs(int delayMs);
void AuroraPrefireSetCooldownMs(int cooldownMs);
void AuroraPrefireSetScanRateMs(int scanRateMs);
void AuroraPrefireSetBox(int left, int top, int right, int bottom);
void AuroraPrefireSetBoxNormalized(double left, double top, double right, double bottom);
void AuroraPrefireSetDrawBox(bool drawBox);
void AuroraPrefireSetOverlayEnabled(bool enabled);
void AuroraPrefireSetOverlayLocked(bool locked);
bool AuroraPrefireOverlayEnabled();
void AuroraPrefireOverlayTick();
void AuroraPrefireToggleDrawBox();
bool AuroraPrefireDrawBox();
void AuroraPrefireResetBox();
void AuroraPrefireBeginBoxEdit();
int AuroraPrefirePollBoxEdit();

int AuroraPrefireMonitorCount();
bool AuroraPrefireMonitorRect(int index, RECT& out);
int AuroraPrefireMonitorIndex();
void AuroraPrefireSetMonitorIndex(int index);
void AuroraPrefireSetPauseWhenMenuOpen(bool pause);
bool AuroraPrefirePausedByMenu();

// Wall Color Analyzer (F1 flow). The analyzer uses the PixelMacro-style bar
// detector internally; the UI never shows colour names, values or swatches.
struct AuroraWallAnalyzerView
{
    bool open = false;
    bool scanning = false;
    bool boxShown = false;
    int stage = 0; // 1 first prompt, 2 first analyzing, 3 first done, 4 second prompt, 5 second analyzing, 6 done
    bool failed = false;
    bool wallDetected = false;
    std::string prompt;
    bool hasDetail = false;
    int offsetX = 3;
    int offsetY = 3;
    int patch[3][3][3] = {};
};

void AuroraPrefireWake();
void AuroraPrefireWallOnHotkey();
void AuroraPrefireWallScan();
void AuroraPrefireWallClose();
void AuroraPrefireWallTick();
AuroraWallAnalyzerView AuroraPrefireWallGetView();
void AuroraPrefireWallCaptureState(int scene);
bool AuroraPrefireTestWallDetection(int kind, int& outSlot, int& r, int& g, int& b);

std::string AuroraPrefireKeyName(int vk);
bool AuroraPrefirePickTargetColor(int slot);

bool AuroraPrefireKeyRecording();
int AuroraPrefireRecordingSlot();
void AuroraPrefireBeginKeyRecording(int slot);
void AuroraPrefireCancelKeyRecording();
void AuroraPrefirePollKeyRecording();

std::string AuroraPrefireNotice();
