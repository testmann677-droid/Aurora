#pragma once

#include <windows.h>

#include <string>

// Drag Edit key macro. Owns low-level keyboard and mouse hooks. On the trigger
// press it optionally taps the Pickaxe or Shotgun bind, then holds the Building
// Edit bind; the confirm key presses and holds after the configured delay. Both
// release when the trigger is released, matching the standalone EditMacro
// sequence. The trigger and confirm keys follow the Keybinds page; hotkeys are
// recordable while the menu is open.

constexpr int kAuroraDragHotkeyCount = 7;
constexpr int kAuroraDragHotkeyToggle = 0;
constexpr int kAuroraDragHotkeyNormal = 1;
constexpr int kAuroraDragHotkeyPickaxe = 2;
constexpr int kAuroraDragHotkeyShotgun = 3;
constexpr int kAuroraDragHotkeyEditStyle = 4;
constexpr int kAuroraDragHotkeySprint = 5;
constexpr int kAuroraDragHotkeyCycle = 6;

// Keybinds page stores mouse buttons as 1001+, ImGui keys below that.
constexpr int kAuroraDragMouseFirst = 1001;
constexpr int kAuroraDragMouseLeft = 1001;
constexpr int kAuroraDragMouseRight = 1002;
constexpr int kAuroraDragMouseMiddle = 1003;
constexpr int kAuroraDragMouse4 = 1004;
constexpr int kAuroraDragMouse5 = 1005;
constexpr int kAuroraDragMouseWheelUp = 1006;
constexpr int kAuroraDragMouseWheelDown = 1007;
constexpr int kAuroraDragMouseLast = 1007;

void AuroraDragMacroStart(HWND window);
void AuroraDragMacroStop();
void AuroraDragMacroTick();

void AuroraDragMacroSetEnabled(bool enabled);
bool AuroraDragMacroEnabled();
void AuroraDragMacroToggleEnabled();
void AuroraDragMacroSetPauseWhenMenuOpen(bool pause);
bool AuroraDragMacroPauseWhenMenuOpen();
bool AuroraDragMacroPausedByMenu();
void AuroraDragMacroSetHotkeyCapture(bool capture);

// Virtual-key code, or 1001..1007 for a mouse bind. Zero clears the bind and
// the engine then refuses to run instead of falling back to a default key.
void AuroraDragMacroSetCodes(int trigger, int confirm);
int AuroraDragMacroTriggerCode();
int AuroraDragMacroConfirmCode();

void AuroraDragMacroSetTriggerSlot(int slot);
int AuroraDragMacroTriggerSlot();
void AuroraDragMacroSetConfirmSlot(int slot);
int AuroraDragMacroConfirmSlot();

void AuroraDragMacroSetHotkey(int index, int virtualKey);
int AuroraDragMacroHotkey(int index);

void AuroraDragMacroSetMode(int mode); // 1 normal, 2 pickaxe, 3 shotgun, 4 sprint
void AuroraDragMacroSetPrefixSlot(int slot);
int AuroraDragMacroPrefixSlot();
int AuroraDragMacroMode();

void AuroraDragMacroSetDelayMs(int milliseconds);
int AuroraDragMacroDelayMs();
void AuroraDragMacroSetPrefixDelayMs(int milliseconds);
int AuroraDragMacroPrefixDelayMs();

// Edit Style shares the trigger but stops after Building Edit: it never
// presses Select and never waits for the Select confirm bind.
void AuroraDragMacroSetEditStyleMode(bool editStyle);
bool AuroraDragMacroEditStyleMode();

// Optional mode cycle. Each call advances one step forward and wraps around.
void AuroraDragMacroSetCycleEnabled(bool enabled);
bool AuroraDragMacroCycleEnabled();
void AuroraDragMacroSetCycleCount(int count);
int AuroraDragMacroCycleCount();
void AuroraDragMacroSetCycleMode(int index, int mode);
int AuroraDragMacroCycleMode(int index);
int AuroraDragMacroCycleStep();

// Prefix binds resolved from Keybinds. Zero means the bind is missing.
void AuroraDragMacroSetModeCodes(int pickaxe, int shotgun);
void AuroraDragMacroSetSprintCode(int sprint);
int AuroraDragMacroSprintCode();
int AuroraDragMacroPickaxeCode();
int AuroraDragMacroShotgunCode();
bool AuroraDragMacroModeBindMissing();

// True while the trigger or confirm bind is missing from Keybinds.
bool AuroraDragMacroBindMissing();

bool AuroraDragMacroHookActive();
bool AuroraDragMacroKeyboardHookActive();
bool AuroraDragMacroMouseHookActive();

// True once per new SendInput failure; `out` receives a short description.
bool AuroraDragMacroTakeInputError(std::string& out);
unsigned long long AuroraDragMacroInputFailures();

// Self-test support: drive the real sequence path the hooks use, and count
// output events Windows accepted through SendInput.
void AuroraDragMacroTestTrigger();
void AuroraDragMacroTestTriggerHold();
void AuroraDragMacroTestRelease();
void AuroraDragMacroTestTriggerHold();
void AuroraDragMacroTestRelease();
void AuroraDragMacroTestTriggerHold();
void AuroraDragMacroTestRelease();
unsigned long long AuroraDragMacroActionCount();

bool AuroraDragMacroConsumeEditStyleToggle();
bool AuroraDragMacroTriggerHeld();
bool AuroraDragMacroConfirmHeld();

// Global hotkey suspension. Releases every synthetic key, invalidates
// pending timer work and clears physical latches so a key held across the
// transition cannot retrigger a sequence.
void AuroraDragMacroPrepareSuspend();
void AuroraDragMacroClearLatches();
