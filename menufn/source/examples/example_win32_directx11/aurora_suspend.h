#pragma once

#include <windows.h>

// One application-wide hotkey suspension state. While it is set, every Aurora
// keyboard/mouse hook, WM_HOTKEY handler and macro trigger ignores input. The
// suspension hotkey itself is a registered hotkey handled by the window
// procedure, so it keeps working while everything else is silent.
bool AuroraHotkeysSuspended();
void AuroraHotkeysSetSuspended(bool suspended);
void AuroraHotkeysToggleSuspended();

// Virtual-key code of the suspension hotkey. Zero disables it.
extern int aurora_suspend_hotkey_vk;
