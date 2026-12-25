#pragma once

#include <cstdint>

struct AuroraSystemStats
{
    float cpuPercent = 0.f;
    float gpuPercent = 0.f;
    float ramPercent = 0.f;
    float ramUsedMb = 0.f;
    float ramTotalMb = 0.f;
    float vramUsedMb = 0.f;
    float vramTotalMb = 0.f;
    bool vramValid = false;
    int processCount = 0;
    float cpuGhz = 0.f;
    bool cpuGhzValid = false;
    int cpuThreads = 0;
    float cpuTempC = 0.f;
    float gpuTempC = 0.f;
    bool cpuTempValid = false;
    bool gpuTempValid = false;
    bool gpuPercentValid = false;
    uint64_t sample = 0;
};

void AuroraSystemMonitorStart();
void AuroraSystemMonitorStop();
AuroraSystemStats AuroraSystemGetStats();
void AuroraSystemSetTempSensor(int sensor);
bool AuroraGpuTemperatureValid(unsigned value);

// Stops sampling while the menu is hidden and resumes on demand. Nothing is
// reading the stats then, and the hardware queries are the expensive part.
void AuroraSystemMonitorSetIdle(bool idle);
