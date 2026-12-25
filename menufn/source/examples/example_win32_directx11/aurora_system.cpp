#include "aurora_system.h"

#include <windows.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <tlhelp32.h>
#include <wbemidl.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace
{
std::thread g_thread;
std::atomic<bool> g_running{ false };
// Sampling pauses while the menu is hidden: nothing displays the stats, and
// NVML/WMI/process snapshots are the expensive part of the monitor.
std::atomic<bool> g_idle{ false };
std::mutex g_waitMutex;
std::condition_variable g_waitCv;
std::mutex g_statsMutex;
AuroraSystemStats g_stats;

float ClampPercent(double value)
{
    return static_cast<float>(std::clamp(value, 0.0, 100.0));
}

uint64_t FileTimeValue(const FILETIME& value)
{
    ULARGE_INTEGER integer;
    integer.LowPart = value.dwLowDateTime;
    integer.HighPart = value.dwHighDateTime;
    return integer.QuadPart;
}

bool QueryCpuTemperature(float& outCelsius)
{
    IWbemLocator* locator = nullptr;
    float best = 0.f;
    bool found = false;

    if (SUCCEEDED(CoCreateInstance(CLSID_WbemLocator, nullptr, CLSCTX_INPROC_SERVER, IID_IWbemLocator, reinterpret_cast<void**>(&locator))) && locator)
    {
        auto queryMax = [&](const wchar_t* namespaceNameText, const wchar_t* queryText, const wchar_t* propertyName)
        {
            IWbemServices* services = nullptr;
            BSTR namespaceName = SysAllocString(namespaceNameText);
            HRESULT result = locator->ConnectServer(namespaceName, nullptr, nullptr, nullptr, 0, nullptr, nullptr, &services);
            SysFreeString(namespaceName);
            if (FAILED(result) || !services)
                return;
            CoSetProxyBlanket(services, RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, nullptr,
                RPC_C_AUTHN_LEVEL_CALL, RPC_C_IMP_LEVEL_IMPERSONATE, nullptr, EOAC_NONE);

            IEnumWbemClassObject* enumerator = nullptr;
            BSTR language = SysAllocString(L"WQL");
            BSTR query = SysAllocString(queryText);
            result = services->ExecQuery(language, query, WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY, nullptr, &enumerator);
            SysFreeString(language);
            SysFreeString(query);

            if (SUCCEEDED(result) && enumerator)
            {
                while (true)
                {
                    IWbemClassObject* object = nullptr;
                    ULONG returned = 0;
                    if (enumerator->Next(WBEM_INFINITE, 1, &object, &returned) != S_OK || returned != 1 || !object)
                        break;
                    VARIANT value;
                    VariantInit(&value);
                    if (SUCCEEDED(object->Get(propertyName, 0, &value, nullptr, nullptr)))
                    {
                        float raw = 0.f;
                        bool hasValue = false;
                        if (value.vt == VT_I4) { raw = static_cast<float>(value.lVal); hasValue = true; }
                        else if (value.vt == VT_UI4) { raw = static_cast<float>(value.ulVal); hasValue = true; }
                        else if (value.vt == VT_I2) { raw = static_cast<float>(value.iVal); hasValue = true; }
                        else if (value.vt == VT_R8) { raw = static_cast<float>(value.dblVal); hasValue = true; }
                        if (hasValue)
                        {
                            const float celsius = raw / 10.f - 273.15f;
                            if (celsius > -30.f && celsius < 150.f)
                            {
                                best = found ? std::max(best, celsius) : celsius;
                                found = true;
                            }
                        }
                    }
                    VariantClear(&value);
                    object->Release();
                }
            }
            if (enumerator)
                enumerator->Release();
            services->Release();
        };

        queryMax(L"ROOT\\WMI", L"SELECT CurrentTemperature FROM MSAcpi_ThermalZoneTemperature", L"CurrentTemperature");
        if (!found)
            queryMax(L"ROOT\\CIMV2", L"SELECT HighPrecisionTemperature FROM Win32_PerfFormattedData_Counters_ThermalZoneInformation", L"HighPrecisionTemperature");
        locator->Release();
    }

    outCelsius = best;
    return found;
}

struct NvmlMemoryInfo
{
    unsigned long long total = 0;
    unsigned long long free = 0;
    unsigned long long used = 0;
};

struct NvmlApi
{
    HMODULE module = nullptr;
    int (*init)() = nullptr;
    int (*shutdown)() = nullptr;
    int (*handleByIndex)(unsigned, void**) = nullptr;
    int (*temperature)(void*, int, unsigned*) = nullptr;
    int (*memoryInfo)(void*, NvmlMemoryInfo*) = nullptr;
    void* device = nullptr;
    bool ready = false;
};

NvmlApi g_nvml;

void InitNvml()
{
    if (g_nvml.module)
        return;
    g_nvml.module = LoadLibraryW(L"nvml.dll");
    if (!g_nvml.module)
        return;
    g_nvml.init = reinterpret_cast<int(*)()>(GetProcAddress(g_nvml.module, "nvmlInit_v2"));
    g_nvml.shutdown = reinterpret_cast<int(*)()>(GetProcAddress(g_nvml.module, "nvmlShutdown"));
    g_nvml.handleByIndex = reinterpret_cast<int(*)(unsigned, void**)>(GetProcAddress(g_nvml.module, "nvmlDeviceGetHandleByIndex_v2"));
    g_nvml.temperature = reinterpret_cast<int(*)(void*, int, unsigned*)>(GetProcAddress(g_nvml.module, "nvmlDeviceGetTemperature"));
    g_nvml.memoryInfo = reinterpret_cast<int(*)(void*, NvmlMemoryInfo*)>(GetProcAddress(g_nvml.module, "nvmlDeviceGetMemoryInfo"));
    if (g_nvml.init && g_nvml.handleByIndex && g_nvml.temperature && g_nvml.init() == 0
        && g_nvml.handleByIndex(0, &g_nvml.device) == 0 && g_nvml.device)
        g_nvml.ready = true;
}

bool ReadGpuTemperature(float& outCelsius)
{
    if (!g_nvml.ready)
        return false;
    unsigned value = 0;
    if (g_nvml.temperature(g_nvml.device, 0, &value) != 0)
        return false;
    outCelsius = static_cast<float>(value);
    return AuroraGpuTemperatureValid(value);
}

bool ReadGpuMemory(float& outUsedMb, float& outTotalMb)
{
    if (!g_nvml.ready || !g_nvml.memoryInfo)
        return false;
    NvmlMemoryInfo info;
    if (g_nvml.memoryInfo(g_nvml.device, &info) != 0 || info.total == 0)
        return false;
    constexpr float kMegabyte = 1024.f * 1024.f;
    outUsedMb = static_cast<float>(info.used) / kMegabyte;
    outTotalMb = static_cast<float>(info.total) / kMegabyte;
    return true;
}

int CountProcesses()
{
    HANDLE snapshot = ::CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE)
        return 0;
    PROCESSENTRY32W entry = {};
    entry.dwSize = sizeof(entry);
    int count = 0;
    if (::Process32FirstW(snapshot, &entry))
    {
        do
        {
            ++count;
        } while (::Process32NextW(snapshot, &entry));
    }
    ::CloseHandle(snapshot);
    return count;
}

struct GpuCounter
{
    PDH_HQUERY query = nullptr;
    PDH_HCOUNTER counter = nullptr;
    bool ready = false;
    bool initialized = false;

    void Init()
    {
        initialized = true;
        if (PdhOpenQueryW(nullptr, 0, &query) != ERROR_SUCCESS)
            return;
        if (PdhAddEnglishCounterW(query, L"\\GPU Engine(*)\\Utilization Percentage", 0, &counter) != ERROR_SUCCESS)
            return;
        PdhCollectQueryData(query);
        ready = true;
    }

    bool Sample(float& outPercent)
    {
        if (!initialized)
            Init();
        if (!ready)
            return false;
        if (PdhCollectQueryData(query) != ERROR_SUCCESS)
            return false;
        DWORD size = 0;
        DWORD count = 0;
        PDH_STATUS status = PdhGetFormattedCounterArrayW(counter, PDH_FMT_DOUBLE, &size, &count, nullptr);
        if (status != PDH_MORE_DATA || size == 0)
            return false;
        std::vector<unsigned char> buffer(size);
        PDH_FMT_COUNTERVALUE_ITEM_W* items = reinterpret_cast<PDH_FMT_COUNTERVALUE_ITEM_W*>(buffer.data());
        status = PdhGetFormattedCounterArrayW(counter, PDH_FMT_DOUBLE, &size, &count, items);
        if (status != ERROR_SUCCESS)
            return false;
        double total = 0.0;
        for (DWORD i = 0; i < count; ++i)
        {
            if (items[i].FmtValue.CStatus == PDH_CSTATUS_VALID_DATA || items[i].FmtValue.CStatus == PDH_CSTATUS_NEW_DATA)
                total += items[i].FmtValue.doubleValue;
        }
        outPercent = ClampPercent(total);
        return true;
    }

    void Close()
    {
        if (query)
            PdhCloseQuery(query);
        query = nullptr;
        counter = nullptr;
        ready = false;
    }
};

GpuCounter g_gpu;

float ReadBaseCpuMhz()
{
    HKEY key = nullptr;
    DWORD mhz = 0;
    DWORD size = sizeof(mhz);
    DWORD type = 0;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", 0, KEY_READ, &key) == ERROR_SUCCESS)
    {
        RegQueryValueExW(key, L"~MHz", nullptr, &type, reinterpret_cast<LPBYTE>(&mhz), &size);
        RegCloseKey(key);
    }
    return mhz > 0 ? static_cast<float>(mhz) : 0.f;
}

// Current core clock = rated clock x reported processor performance. This is
// the same signal Task Manager uses for its live GHz readout.
struct CpuPerfCounter
{
    PDH_HQUERY query = nullptr;
    PDH_HCOUNTER counter = nullptr;
    bool ready = false;
    bool initialized = false;

    void Init()
    {
        initialized = true;
        if (PdhOpenQueryW(nullptr, 0, &query) != ERROR_SUCCESS)
            return;
        if (PdhAddEnglishCounterW(query, L"\\Processor Information(_Total)\\% Processor Performance", 0, &counter) != ERROR_SUCCESS)
            return;
        PdhCollectQueryData(query);
        ready = true;
    }

    bool Sample(float& outPercent)
    {
        if (!initialized)
            Init();
        if (!ready)
            return false;
        if (PdhCollectQueryData(query) != ERROR_SUCCESS)
            return false;
        PDH_FMT_COUNTERVALUE value = {};
        if (PdhGetFormattedCounterValue(counter, PDH_FMT_DOUBLE, nullptr, &value) != ERROR_SUCCESS)
            return false;
        if (value.CStatus != PDH_CSTATUS_VALID_DATA && value.CStatus != PDH_CSTATUS_NEW_DATA)
            return false;
        outPercent = static_cast<float>(value.doubleValue);
        return true;
    }

    void Close()
    {
        if (query)
            PdhCloseQuery(query);
        query = nullptr;
        counter = nullptr;
        ready = false;
    }
};

CpuPerfCounter g_cpuPerf;

std::atomic<int> g_tempSensorChoice{ 0 };

void MonitorThread()
{
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    InitNvml();
    const float baseCpuMhz = ReadBaseCpuMhz();
    SYSTEM_INFO systemInfo = {};
    GetSystemInfo(&systemInfo);
    const int cpuThreads = static_cast<int>(systemInfo.dwNumberOfProcessors);

    FILETIME previousIdle = {};
    FILETIME previousKernel = {};
    FILETIME previousUser = {};
    GetSystemTimes(&previousIdle, &previousKernel, &previousUser);

    bool wmiAvailable = true;
    int wmiFailures = 0;
    bool skipCpuSample = false;
    bool wasIdle = false;

    // Publish a usable RAM sample before the first (potentially slow) tick.
    {
        AuroraSystemStats initial;
        MEMORYSTATUSEX memory = {};
        memory.dwLength = sizeof(memory);
        if (GlobalMemoryStatusEx(&memory))
        {
            initial.ramPercent = static_cast<float>(memory.dwMemoryLoad);
            initial.ramTotalMb = static_cast<float>(memory.ullTotalPhys) / (1024.f * 1024.f);
            initial.ramUsedMb = static_cast<float>(memory.ullTotalPhys - memory.ullAvailPhys) / (1024.f * 1024.f);
        }
        initial.cpuThreads = cpuThreads;
        initial.cpuGhz = baseCpuMhz / 1000.f;
        initial.cpuGhzValid = baseCpuMhz > 0.f;
        std::lock_guard<std::mutex> lock(g_statsMutex);
        g_stats = initial;
    }

    while (g_running.load(std::memory_order_relaxed))
    {
        if (g_idle.load(std::memory_order_relaxed))
        {
            // Sleep with no timeout while the menu is hidden. Stop and resume
            // both notify this condition, so the thread wakes only on a real
            // state change instead of twice a second for nothing.
            std::unique_lock<std::mutex> lock(g_waitMutex);
            g_waitCv.wait(lock, []
            {
                return !g_running.load(std::memory_order_relaxed)
                    || !g_idle.load(std::memory_order_relaxed);
            });
            wasIdle = true;
            continue;
        }
        if (wasIdle)
        {
            // Round 31: restart the CPU delta after a hidden period, so the
            // first readout covers one second, not the whole hidden time.
            wasIdle = false;
            GetSystemTimes(&previousIdle, &previousKernel, &previousUser);
            skipCpuSample = true;
        }

        AuroraSystemStats stats;
        {
            std::lock_guard<std::mutex> lock(g_statsMutex);
            stats = g_stats;
        }

        FILETIME idle = {};
        FILETIME kernel = {};
        FILETIME user = {};
        if (GetSystemTimes(&idle, &kernel, &user))
        {
            if (!skipCpuSample)
            {
                const uint64_t idleValue = FileTimeValue(idle);
                const uint64_t kernelValue = FileTimeValue(kernel);
                const uint64_t userValue = FileTimeValue(user);
                const uint64_t idleDelta = idleValue - FileTimeValue(previousIdle);
                const uint64_t kernelDelta = kernelValue - FileTimeValue(previousKernel);
                const uint64_t userDelta = userValue - FileTimeValue(previousUser);
                const uint64_t total = kernelDelta + userDelta;
                if (total > 0)
                    stats.cpuPercent = ClampPercent((1.0 - static_cast<double>(idleDelta) / static_cast<double>(total)) * 100.0);
            }
            skipCpuSample = false;
            previousIdle = idle;
            previousKernel = kernel;
            previousUser = user;
        }

        MEMORYSTATUSEX memory = {};
        memory.dwLength = sizeof(memory);
        if (GlobalMemoryStatusEx(&memory))
        {
            stats.ramPercent = static_cast<float>(memory.dwMemoryLoad);
            stats.ramTotalMb = static_cast<float>(memory.ullTotalPhys) / (1024.f * 1024.f);
            stats.ramUsedMb = static_cast<float>(memory.ullTotalPhys - memory.ullAvailPhys) / (1024.f * 1024.f);
        }
        stats.cpuThreads = cpuThreads;

        float cpuPerformance = 0.f;
        if (baseCpuMhz > 0.f && g_cpuPerf.Sample(cpuPerformance))
        {
            stats.cpuGhz = std::clamp(baseCpuMhz * cpuPerformance / 100.f / 1000.f, 0.10f, 12.f);
            stats.cpuGhzValid = true;
        }
        else if (baseCpuMhz > 0.f)
        {
            stats.cpuGhz = baseCpuMhz / 1000.f;
            stats.cpuGhzValid = true;
        }
        else
        {
            stats.cpuGhzValid = false;
        }

        float gpuPercent = 0.f;
        if (g_gpu.Sample(gpuPercent))
        {
            stats.gpuPercent = gpuPercent;
            stats.gpuPercentValid = true;
        }
        else
        {
            stats.gpuPercentValid = false;
        }

        float vramUsedMb = 0.f;
        float vramTotalMb = 0.f;
        if (ReadGpuMemory(vramUsedMb, vramTotalMb))
        {
            stats.vramUsedMb = vramUsedMb;
            stats.vramTotalMb = vramTotalMb;
            stats.vramValid = true;
        }
        else
        {
            stats.vramValid = false;
        }

        const int processCount = CountProcesses();
        if (processCount > 0)
            stats.processCount = processCount;

        stats.sample += 1;
        {
            std::lock_guard<std::mutex> lock(g_statsMutex);
            g_stats = stats;
        }

        // Temperatures are expensive, so they run less often and only after
        // fresh stats have been published.
        {
            // Round 31: query only the temperature source the Home card shows.
            // The other source is not sampled and reports not valid.
            if (g_tempSensorChoice.load(std::memory_order_relaxed) == 0)
            {
                float gpuTemp = 0.f;
                if (ReadGpuTemperature(gpuTemp))
                {
                    stats.gpuTempC = gpuTemp;
                    stats.gpuTempValid = true;
                }
                else
                {
                    stats.gpuTempValid = false;
                }
                stats.cpuTempValid = false;
            }
            else
            {
                stats.gpuTempValid = false;
                if (wmiAvailable)
                {
                    float cpuTemp = 0.f;
                    if (QueryCpuTemperature(cpuTemp))
                    {
                        stats.cpuTempC = cpuTemp;
                        stats.cpuTempValid = true;
                        wmiFailures = 0;
                    }
                    else
                    {
                        stats.cpuTempValid = false;
                        if (++wmiFailures >= 2)
                            wmiAvailable = false;
                    }
                }
                else
                {
                    stats.cpuTempValid = false;
                }
            }

            std::lock_guard<std::mutex> lock(g_statsMutex);
            g_stats.gpuTempC = stats.gpuTempC;
            g_stats.gpuTempValid = stats.gpuTempValid;
            g_stats.cpuTempC = stats.cpuTempC;
            g_stats.cpuTempValid = stats.cpuTempValid;
        }

        // Round 31: sample once every two seconds instead of every second;
        // the temperature source is still read on each tick (every 2 s).
        // Sleep until the next sample instead of waking twenty times a second to
        // re-check the stop flag. Stop and resume wake it immediately.
        std::unique_lock<std::mutex> lock(g_waitMutex);
        g_waitCv.wait_for(lock, std::chrono::milliseconds(2000), []
        {
            return !g_running.load(std::memory_order_relaxed)
                || g_idle.load(std::memory_order_relaxed);
        });
    }

    g_gpu.Close();
    g_cpuPerf.Close();
    if (g_nvml.ready && g_nvml.shutdown)
        g_nvml.shutdown();
    if (g_nvml.module)
        FreeLibrary(g_nvml.module);
    g_nvml = {};
    CoUninitialize();
}
} // namespace

void AuroraSystemMonitorStart()
{
    if (g_running.load())
        return;
    g_idle.store(false);
    g_running.store(true);
    g_thread = std::thread(MonitorThread);
}

void AuroraSystemMonitorStop()
{
    if (!g_running.exchange(false))
        return;
    g_waitCv.notify_all();
    if (g_thread.joinable())
        g_thread.join();
}

void AuroraSystemMonitorSetIdle(bool idle)
{
    if (g_idle.exchange(idle) == idle)
        return;
    g_waitCv.notify_all();
}

void AuroraSystemSetTempSensor(int sensor)
{
    g_tempSensorChoice.store(sensor != 0 ? 1 : 0, std::memory_order_relaxed);
}

bool AuroraGpuTemperatureValid(unsigned value)
{
    return value >= 1u && value <= 150u;
}

AuroraSystemStats AuroraSystemGetStats()
{
    std::lock_guard<std::mutex> lock(g_statsMutex);
    return g_stats;
}
