#include "aurora_suspend.h"

#include "aurora_dragmacro.h"
#include "aurora_utility.h"

#include <atomic>

int aurora_suspend_hotkey_vk = VK_PAUSE;

namespace
{
    std::atomic<bool> g_suspended{ false };

    void NotifyEngines(bool suspended)
    {
        if (suspended)
        {
            // Release everything first, then drop the latches. Both engines
            // take their own locks, so this must run outside any hook lock.
            AuroraDragMacroPrepareSuspend();
            AuroraUtilityPrepareSuspend();
        }
        else
        {
            AuroraDragMacroClearLatches();
            AuroraUtilityClearLatches();
        }
    }
}

bool AuroraHotkeysSuspended()
{
    return g_suspended.load(std::memory_order_acquire);
}

void AuroraHotkeysSetSuspended(bool suspended)
{
    if (g_suspended.exchange(suspended, std::memory_order_acq_rel) == suspended)
        return;
    NotifyEngines(suspended);
}

void AuroraHotkeysToggleSuspended()
{
    AuroraHotkeysSetSuspended(!AuroraHotkeysSuspended());
}
