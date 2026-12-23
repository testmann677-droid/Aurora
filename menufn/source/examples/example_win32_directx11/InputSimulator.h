#pragma once

#include "Types.h"
#include <string>

namespace pm {

enum class MacroPattern { None, Combo, Click };

// Reads the physical trigger-key state at trigger time. The combo key wins if
// both are held (or if the user recorded the same key for both).
MacroPattern DetectTriggerPattern(UINT clickKey, UINT comboKey);

// Injects the macro with SendInput. Returns false and fills `error` when the
// OS refuses the synthetic input (for example UIPI protection).
bool FireMacro(MacroPattern pattern, std::string& error);

// Sends one bind as a real key/mouse event. `virtualKey` uses Windows virtual
// keys, so VK_XBUTTON2 is Mouse 5 and VK_LBUTTON is a left click.
bool SendVirtualBind(UINT virtualKey, bool down, std::string& error);
bool TapVirtualBind(UINT virtualKey, std::string& error);
bool SendLeftClick(std::string& error);

} // namespace pm
