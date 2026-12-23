#include "InputSimulator.h"
#include "KeyUtils.h"

#include <windows.h>

namespace pm {
namespace {

std::string LastErrorText(const char* what) {
    return std::string(what) + " (Windows error " + std::to_string(GetLastError()) + ").";
}

bool SendMouseEvents(INPUT* inputs, UINT count, std::string& error) {
    if (!SendInputChecked(inputs, count)) {
        error = LastErrorText("SendInput was rejected; the foreground window may be elevated (UIPI)");
        return false;
    }
    return true;
}

} // namespace

MacroPattern DetectTriggerPattern(UINT clickKey, UINT comboKey) {
    if (IsTriggerKeyDown(comboKey)) return MacroPattern::Combo;
    if (IsTriggerKeyDown(clickKey)) return MacroPattern::Click;
    return MacroPattern::None;
}

bool FireMacro(MacroPattern pattern, std::string& error) {
    error.clear();
    if (pattern == MacroPattern::None) {
        error = "No trigger modifier is held.";
        return false;
    }

    // One SendInput call keeps the whole click in the same input batch. The old
    // 10 ms sleeps added 20-30 ms of dead time to every scanner click.
    INPUT inputs[4]{};
    UINT count = 0;
    auto add = [&](DWORD flags, DWORD data = 0) {
        inputs[count].type = INPUT_MOUSE;
        inputs[count].mi.dwFlags = flags;
        inputs[count].mi.mouseData = data;
        ++count;
    };

    add(MOUSEEVENTF_LEFTDOWN);
    if (pattern == MacroPattern::Combo) {
        add(MOUSEEVENTF_XDOWN, XBUTTON2);
        add(MOUSEEVENTF_XUP, XBUTTON2);
    }
    add(MOUSEEVENTF_LEFTUP);
    return SendMouseEvents(inputs, count, error);
}

bool SendVirtualBind(UINT virtualKey, bool down, std::string& error) {
    error.clear();
    if (virtualKey == 0 || virtualKey > 0xFF) {
        error = "The required Keybinds entry is not set.";
        return false;
    }

    INPUT input{};
    if (virtualKey == VK_LBUTTON || virtualKey == VK_RBUTTON || virtualKey == VK_MBUTTON
        || virtualKey == VK_XBUTTON1 || virtualKey == VK_XBUTTON2) {
        input.type = INPUT_MOUSE;
        if (virtualKey == VK_LBUTTON)
            input.mi.dwFlags = down ? MOUSEEVENTF_LEFTDOWN : MOUSEEVENTF_LEFTUP;
        else if (virtualKey == VK_RBUTTON)
            input.mi.dwFlags = down ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_RIGHTUP;
        else if (virtualKey == VK_MBUTTON)
            input.mi.dwFlags = down ? MOUSEEVENTF_MIDDLEDOWN : MOUSEEVENTF_MIDDLEUP;
        else {
            input.mi.dwFlags = down ? MOUSEEVENTF_XDOWN : MOUSEEVENTF_XUP;
            input.mi.mouseData = virtualKey == VK_XBUTTON2 ? XBUTTON2 : XBUTTON1;
        }
    } else {
        input.type = INPUT_KEYBOARD;
        input.ki.wVk = static_cast<WORD>(virtualKey);
        input.ki.dwFlags = down ? 0 : KEYEVENTF_KEYUP;
    }

    if (!SendInputChecked(&input, 1)) {
        error = LastErrorText("SendInput was rejected; the foreground window may be elevated (UIPI)");
        return false;
    }
    return true;
}

bool TapVirtualBind(UINT virtualKey, std::string& error) {
    const bool downOk = SendVirtualBind(virtualKey, true, error);
    if (!downOk) {
        // Always try to clear the key so a partial send can never stay held.
        std::string releaseError;
        SendVirtualBind(virtualKey, false, releaseError);
        return false;
    }
    Sleep(18);
    return SendVirtualBind(virtualKey, false, error);
}

bool SendLeftClick(std::string& error) {
    return TapVirtualBind(VK_LBUTTON, error);
}

} // namespace pm
