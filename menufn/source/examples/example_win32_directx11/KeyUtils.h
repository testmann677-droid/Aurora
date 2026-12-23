#pragma once

#include <windows.h>
#include <string>

namespace pm {

// Shared SendInput wrapper. Returns true only when every event was inserted.
bool SendInputChecked(const INPUT* inputs, UINT count);
// Sends key-ups for every synthetic key or mouse button still held by any
// Aurora engine. Returns the number of release events sent.
int ReleaseAllHeldInputs();
int InputFailureCount();

// Output trace for the self-tests: every key-down and mouse-button-down that
// SendInputChecked actually inserted, in order. Not used by the engines.
void OutputTraceReset();
int OutputTraceCount();
bool OutputTraceHasKey(int virtualKey);
int OutputTraceIndexOfKey(int virtualKey);
int OutputTraceIndexOfKeyAfter(int virtualKey, int afterIndex);
bool OutputTraceHasMouseButton(int button);

// Auto-reset event signaled by the low-level hooks on physical input. Lets the
// prefire engine sleep until a key or mouse button changes instead of polling.
HANDLE InputActivityEvent();
void SignalInputActivity();

// Keyboard keys plus the two side mouse buttons can be used as held triggers.
// The primary mouse buttons are excluded because the macro itself clicks them.
bool IsBindableTriggerKey(UINT virtualKey);

bool IsTriggerKeyDown(UINT virtualKey);

// Human-readable key name ("Left Shift", "F", "Mouse 4", ...).
std::string VirtualKeyName(UINT virtualKey);

// Scan code for SendInput/GetKeyNameText, with the 0xE000 prefix for extended
// keys. Returns 0 when the key has no scan code.
UINT VirtualKeyScanCode(UINT virtualKey);

// Captures the next key pressed while the owning window is focused. The state
// of every key is snapshotted when recording starts, so a key that was already
// held (for example the mouse button used to click "Record") is ignored.
class KeyRecorder {
public:
    void Begin(HWND owner);
    void Cancel();
    bool Active() const { return active_; }
    bool UnbindPending() const { return unbindPending_; }
    bool ConsumeUnbind() { const bool v = unbind_; unbind_ = false; return v; }

    // Poll once per UI frame. Returns the captured virtual key, or 0 if none.
    // Escape cancels. Recording also stops itself after a capture.
    UINT Poll();

private:
    bool active_ = false;
    HWND owner_ = nullptr;
    bool down_[256] = {};
    bool unbindPending_ = false;
    bool unbind_ = false;
    unsigned long long escapeDeadline_ = 0;
};

} // namespace pm
