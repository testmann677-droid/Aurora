#include "aurora_perf.h"

#include "aurora_dragmacro.h"
#include "aurora_pages.h"
#include "aurora_prefire.h"
#include "aurora_utility.h"

#include <windows.h>
#include <psapi.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <fstream>

#pragma comment(lib, "psapi.lib")

namespace
{
std::string NormalizeStateName(const std::string& name)
{
    std::string out;
    out.reserve(name.size());
    for (char ch : name)
    {
        if (ch == '-' || ch == ' ')
            out.push_back('_');
        else
            out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
    }
    return out;
}

void DisableAllMacros()
{
    AuroraDragMacroSetEnabled(false);
    AuroraUtilitySetRapidEnabled(false);
    AuroraUtilitySetRapidResetEnabled(false);
    AuroraUtilitySetPickupEnabled(false);
    AuroraUtilitySetAutoBuildEnabled(false);
    AuroraUtilitySetWallRetakeEnabled(false);
    AuroraPrefireSetEnabled(false);
}
} // namespace

AuroraPerfState AuroraPerfParseState(const std::string& name)
{
    const std::string key = NormalizeStateName(name);
    if (key == "idle_hidden" || key == "hidden")
        return AuroraPerfState::IdleHidden;
    if (key == "idle_menu_open" || key == "menu_open" || key == "idle_visible")
        return AuroraPerfState::IdleMenuOpen;
    if (key == "armed_drag_edit" || key == "armed_drag")
        return AuroraPerfState::ArmedDragEdit;
    if (key == "armed_rapid_edit" || key == "armed_rapid")
        return AuroraPerfState::ArmedRapidEdit;
    if (key == "armed_rapid_reset")
        return AuroraPerfState::ArmedRapidReset;
    if (key == "armed_pickup")
        return AuroraPerfState::ArmedPickup;
    if (key == "armed_auto_build" || key == "armed_autobuild")
        return AuroraPerfState::ArmedAutoBuild;
    if (key == "armed_wall_retake" || key == "armed_wall")
        return AuroraPerfState::ArmedWallRetake;
    if (key == "armed_prefire")
        return AuroraPerfState::ArmedPrefire;
    if (key == "armed_crosshair" || key == "armed_crosshair_overlay")
        return AuroraPerfState::ArmedCrosshair;
    return AuroraPerfState::None;
}

const char* AuroraPerfStateName(AuroraPerfState state)
{
    switch (state)
    {
    case AuroraPerfState::IdleHidden: return "idle_hidden";
    case AuroraPerfState::IdleMenuOpen: return "idle_menu_open";
    case AuroraPerfState::ArmedDragEdit: return "armed_drag_edit";
    case AuroraPerfState::ArmedRapidEdit: return "armed_rapid_edit";
    case AuroraPerfState::ArmedRapidReset: return "armed_rapid_reset";
    case AuroraPerfState::ArmedPickup: return "armed_pickup";
    case AuroraPerfState::ArmedAutoBuild: return "armed_auto_build";
    case AuroraPerfState::ArmedWallRetake: return "armed_wall_retake";
    case AuroraPerfState::ArmedPrefire: return "armed_prefire";
    case AuroraPerfState::ArmedCrosshair: return "armed_crosshair";
    default: return "none";
    }
}

bool AuroraPerfStateIsVisible(AuroraPerfState state)
{
    return state == AuroraPerfState::IdleMenuOpen;
}

bool AuroraPerfStateIsArmed(AuroraPerfState state)
{
    switch (state)
    {
    case AuroraPerfState::ArmedDragEdit:
    case AuroraPerfState::ArmedRapidEdit:
    case AuroraPerfState::ArmedRapidReset:
    case AuroraPerfState::ArmedPickup:
    case AuroraPerfState::ArmedAutoBuild:
    case AuroraPerfState::ArmedWallRetake:
    case AuroraPerfState::ArmedPrefire:
    case AuroraPerfState::ArmedCrosshair:
        return true;
    default:
        return false;
    }
}

void AuroraPerfResetState()
{
    DisableAllMacros();
}

void AuroraPerfApplyState(AuroraPerfState state)
{
    DisableAllMacros();
    switch (state)
    {
    case AuroraPerfState::ArmedDragEdit:
        AuroraDragMacroSetEnabled(true);
        break;
    case AuroraPerfState::ArmedRapidEdit:
        AuroraUtilitySetRapidEnabled(true);
        break;
    case AuroraPerfState::ArmedRapidReset:
        AuroraUtilitySetRapidResetEnabled(true);
        break;
    case AuroraPerfState::ArmedPickup:
        AuroraUtilitySetPickupEnabled(true);
        break;
    case AuroraPerfState::ArmedAutoBuild:
        AuroraUtilitySetAutoBuildEnabled(true);
        break;
    case AuroraPerfState::ArmedWallRetake:
        AuroraUtilitySetWallRetakeEnabled(true);
        break;
    case AuroraPerfState::ArmedPrefire:
        AuroraPrefireSetEnabled(true);
        break;
    case AuroraPerfState::ArmedCrosshair:
        aurora_crosshair_overlay_enabled = true;
        aurora_crosshair_active_slot = std::clamp(aurora_crosshair_active_slot, 0, kAuroraCrosshairSlotCount - 1);
        aurora_crosshair_presets[aurora_crosshair_active_slot].enabled = true;
        break;
    default:
        break;
    }
}

AuroraPerfMemory AuroraPerfReadMemory()
{
    AuroraPerfMemory memory;
    PROCESS_MEMORY_COUNTERS_EX counters = {};
    counters.cb = sizeof(counters);
    if (::GetProcessMemoryInfo(::GetCurrentProcess(),
            reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters), sizeof(counters)))
    {
        const double toMb = 1.0 / (1024.0 * 1024.0);
        memory.workingSetMb = static_cast<double>(counters.WorkingSetSize) * toMb;
        memory.privateMb = static_cast<double>(counters.PrivateUsage) * toMb;
        // "RAM" in the report is the resident working set: the memory the
        // process actually holds in physical RAM.
        memory.ramMb = memory.workingSetMb;
    }
    return memory;
}

std::string AuroraPerfBuildReport(AuroraPerfState state,
    double elapsedSeconds,
    double cpuMs,
    double cpuPercent,
    const AuroraPerfMemory& memory,
    unsigned long long framesRendered,
    unsigned long long presents,
    unsigned long long loopWakeups,
    int audioDeviceOpen,
    double prefireScanHz)
{
    const bool hidden = !AuroraPerfStateIsVisible(state);
    const unsigned long long hiddenPresents = hidden ? presents : 0ull;
    char report[1200] = {};
    std::snprintf(report, sizeof(report),
        "Aurora perf probe\n"
        "state %s\n"
        "mode %s\n"
        "armed %d\n"
        "seconds %.2f\n"
        "cpu_ms %.2f\n"
        "cpu_percent %.3f\n"
        "ram_mb %.2f\n"
        "working_set_mb %.2f\n"
        "private_mb %.2f\n"
        "frames_rendered %llu\n"
        "presents %llu\n"
        "presents_while_hidden %llu\n"
        "loop_wakeups %llu\n"
        "hidden_loop_wakeups %llu\n"
        "audio_device_open %d\n"
        "prefire_scan_hz %.2f\n",
        AuroraPerfStateName(state),
        hidden ? "hidden" : "visible",
        AuroraPerfStateIsArmed(state) ? 1 : 0,
        elapsedSeconds,
        cpuMs,
        cpuPercent,
        memory.ramMb,
        memory.workingSetMb,
        memory.privateMb,
        framesRendered,
        presents,
        hiddenPresents,
        loopWakeups,
        loopWakeups,
        audioDeviceOpen,
        prefireScanHz);
    return std::string(report);
}

bool AuroraPerfWriteReport(const std::wstring& path, const std::string& report)
{
    if (path.empty())
        return false;
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file)
        return false;
    file << report;
    return file.good();
}
