#pragma once

#include <windows.h>

// Internal bind values for wheel binds. Windows has no virtual-key code for a
// wheel notch, so the utility engine uses these two values internally.
constexpr int kAuroraUtilityWheelUp = 2001;
constexpr int kAuroraUtilityWheelDown = 2002;

// Shared macro engine for the small hold/toggle utilities.
//
// Rapid Edit / Rapid Reset / Pickup run their sequence while their trigger is
// held. Auto Build is a toggle that keeps the Place Building key injected down
// until the same activation key is pressed again. All bind values are Windows
// virtual-key codes; zero means the bind is missing.

struct AuroraUtilityBindings
{
    int rapidEdit = 0;       // Building Edit, selected slot (also the trigger)
    int rapidSelect = 0;     // Select Building Edit, first slot
    int rapidResetTrigger = 0; // Reset Building Edit, first slot
    int rapidResetEdit = 0;  // Building Edit, first slot
    int rapidSelectFirst = 0; // Select Building Edit, first slot
    int pickup = 0;          // Interact
    int autoBuild = 0;       // Place Building, selected slot
    int wallBuild = 0;       // Wall Retake: Place Building output
    int wallWall = 0;        // Wall Retake: Wall tap output
    int rapidEditAlt = 0;    // Building Edit, other slot
    int rapidSelectAlt = 0;  // Select Building Edit, other slot
};

enum AuroraUtilityHotkeyIndex : int
{
    AuroraUtilityHotkeyRapidEdit = 0,
    AuroraUtilityHotkeyRapidReset,
    AuroraUtilityHotkeyPickup,
    AuroraUtilityHotkeyAutoBuild,
    AuroraUtilityHotkeyCount
};

void AuroraUtilityStart(HWND window);
void AuroraUtilityStop();
void AuroraUtilityTick();

void AuroraUtilitySetPauseWhenMenuOpen(bool pause);
void AuroraUtilitySetBindings(const AuroraUtilityBindings& bindings);
AuroraUtilityBindings AuroraUtilityGetBindings();

void AuroraUtilitySetRapidSelectedMode(int mode);
int AuroraUtilityRapidSelectedMode();
void AuroraUtilitySetRapidEnabled(bool enabled);
bool AuroraUtilityRapidEnabled();
void AuroraUtilitySetRapidDelayMs(int milliseconds);
int AuroraUtilityRapidDelayMs();
void AuroraUtilitySetRapidEditSlot(int slot);
int AuroraUtilityRapidEditSlot();
void AuroraUtilitySetRapidSelectSlot(int slot);
int AuroraUtilityRapidSelectSlot();

void AuroraUtilitySetRapidResetEnabled(bool enabled);
bool AuroraUtilityRapidResetEnabled();
void AuroraUtilitySetRapidResetDelayMs(int milliseconds);
int AuroraUtilityRapidResetDelayMs();
void AuroraUtilitySetRapidResetEditSlot(int slot);
int AuroraUtilityRapidResetEditSlot();
void AuroraUtilitySetRapidResetSelectSlot(int slot);
int AuroraUtilityRapidResetSelectSlot();

void AuroraUtilitySetPickupEnabled(bool enabled);
bool AuroraUtilityPickupEnabled();
void AuroraUtilitySetPickupDelayMs(int milliseconds);
int AuroraUtilityPickupDelayMs();
void AuroraUtilitySetPickupDelayTenths(int tenthMilliseconds);
int AuroraUtilityPickupDelayTenths();
int AuroraUtilityPickupMeasuredMs();
int AuroraUtilityPickupMeasuredTenths();
void AuroraUtilitySetPickupTrigger(int code);
int AuroraUtilityPickupTrigger();

void AuroraUtilitySetAutoBuildEnabled(bool enabled);
bool AuroraUtilityAutoBuildEnabled();
void AuroraUtilitySetAutoBuildSlot(int slot);
int AuroraUtilityAutoBuildSlot();
void AuroraUtilitySetAutoBuildTrigger(int code);
int AuroraUtilityAutoBuildTrigger();

void AuroraUtilitySetWallRetakeEnabled(bool enabled);
bool AuroraUtilityWallRetakeEnabled();
void AuroraUtilitySetWallRetakeActivation(int code);
int AuroraUtilityWallRetakeActivation();
void AuroraUtilitySetWallRetakeShoot(int code);
int AuroraUtilityWallRetakeShoot();
void AuroraUtilitySetWallRetakeSlots(int buildSlot, int wallSlot);
int AuroraUtilityWallRetakeBuildSlot();
int AuroraUtilityWallRetakeWallSlot();
bool AuroraUtilityWallRetakeHolding();

void AuroraUtilitySetHotkey(int index, int virtualKey);
int AuroraUtilityHotkey(int index);
void AuroraUtilitySetHotkeyCapture(bool capture);

bool AuroraUtilityRapidHeld();
bool AuroraUtilityRapidResetHeld();
bool AuroraUtilityPickupHeld();
bool AuroraUtilityAutoBuildHolding();
bool AuroraUtilityHookActive();
bool AuroraUtilityKeyboardHookActive();
bool AuroraUtilityMouseHookActive();

// 0 = none, 1 = Rapid Edit bind missing, 2 = Rapid Reset bind missing,
// 3 = Pickup bind missing, 4 = Auto Build bind missing.
int AuroraUtilityWarningCode();

// Self-test support: route a synthetic trigger through the same input handlers
// the low-level hooks use, and count output events Windows accepted.
void AuroraUtilityTestKeyboardInput(int virtualKey, bool down);
void AuroraUtilityTestMouseInput(int virtualKey, bool down);
unsigned long long AuroraUtilityActionCount();

// Global hotkey suspension hooks: release the held Place Building key and
// drop every physical latch so nothing retriggers when suspension ends.
void AuroraUtilityPrepareSuspend();
void AuroraUtilityClearLatches();
