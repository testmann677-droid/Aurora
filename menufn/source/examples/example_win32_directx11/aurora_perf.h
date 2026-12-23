#pragma once

#include <string>

// Performance probe states used by --perf-probe. Each state runs in its own
// process, warms up, measures CPU time, RAM, frames, presents and loop
// wakeups, then writes a key/value report file.
enum class AuroraPerfState
{
    None = 0,
    IdleHidden,
    IdleMenuOpen,
    ArmedDragEdit,
    ArmedRapidEdit,
    ArmedRapidReset,
    ArmedPickup,
    ArmedAutoBuild,
    ArmedWallRetake,
    ArmedPrefire,
    ArmedCrosshair
};

AuroraPerfState AuroraPerfParseState(const std::string& name);
const char* AuroraPerfStateName(AuroraPerfState state);
bool AuroraPerfStateIsVisible(AuroraPerfState state);
bool AuroraPerfStateIsArmed(AuroraPerfState state);

// Applies the feature flags for a probe state (all features off first, then the
// one requested feature on). The probe process never saves config.
void AuroraPerfApplyState(AuroraPerfState state);
void AuroraPerfResetState();

struct AuroraPerfMemory
{
    double ramMb = 0.0;
    double workingSetMb = 0.0;
    double privateMb = 0.0;
};

AuroraPerfMemory AuroraPerfReadMemory();

std::string AuroraPerfBuildReport(AuroraPerfState state,
    double elapsedSeconds,
    double cpuMs,
    double cpuPercent,
    const AuroraPerfMemory& memory,
    unsigned long long framesRendered,
    unsigned long long presents,
    unsigned long long loopWakeups,
    int audioDeviceOpen,
    double prefireScanHz);

bool AuroraPerfWriteReport(const std::wstring& path, const std::string& report);
