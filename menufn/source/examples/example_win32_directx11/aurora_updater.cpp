// Round 24: silent auto updater implementation.
// Everything here is plain C++17 + Win32 (WinHTTP for HTTPS, CNG for SHA-256).
// The worker thread does the network work; the UI only reads a small state
// block under a mutex and never waits on the network.

#include "aurora_updater.h"

#include <windows.h>
#include <winhttp.h>
#include <bcrypt.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <filesystem>
#include <fstream>
#include <functional>
#include <mutex>
#include <system_error>
#include <thread>
#include <vector>

#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "bcrypt.lib")

namespace
{
constexpr const wchar_t* kDefaultApiUrl =
    L"https://api.github.com/repos/testmann677-droid/Aurora/releases/tags/aurora-latest";
constexpr ULONGLONG kBannerDelayMs = 1800;
constexpr ULONGLONG kTestBannerDelayMs = 140;
constexpr std::size_t kMaxReleaseJson = 2u * 1024u * 1024u;
constexpr std::size_t kMaxUpdateExe = 64u * 1024u * 1024u;

struct RawAsset
{
    std::string name;
    std::string url;
};

struct UpdaterCore
{
    std::mutex mutex;
    std::condition_variable cv;
    std::thread worker;
    std::atomic<bool> workerDone{ true };
    bool stop = false;

    AuroraUpdateState state = AuroraUpdateDisabled;
    std::string status = "Updates are not available in this mode.";
    std::string latestLabel;
    std::string availableExeName;
    std::string availableExeUrl;
    std::string availableShaUrl;
    std::wstring apiUrl = kDefaultApiUrl;
    std::wstring targetExe;
    std::wstring markerFile;
    bool testMode = false;
    bool visible = false;
    bool exitRequested = false;
    ULONGLONG availableTick = 0;
};

// Allocated once and never freed: a detached worker can never touch a
// destroyed mutex while the process exits.
UpdaterCore* g_core = nullptr;

UpdaterCore* Core()
{
    if (!g_core)
        g_core = new UpdaterCore();
    return g_core;
}

std::string Narrow(const std::wstring& text)
{
    if (text.empty())
        return std::string();
    const int size = ::WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()),
        nullptr, 0, nullptr, nullptr);
    if (size <= 0)
        return std::string();
    std::string out(static_cast<std::size_t>(size), '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), &out[0], size, nullptr, nullptr);
    return out;
}

std::wstring Wide(const std::string& text)
{
    if (text.empty())
        return std::wstring();
    const int size = ::MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0);
    if (size <= 0)
        return std::wstring();
    std::wstring out(static_cast<std::size_t>(size), L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), &out[0], size);
    return out;
}

std::wstring CurrentExePath()
{
    std::wstring buffer(MAX_PATH, L'\0');
    for (;;)
    {
        const DWORD length = ::GetModuleFileNameW(nullptr, &buffer[0], static_cast<DWORD>(buffer.size()));
        if (length == 0)
            return std::wstring();
        if (length < buffer.size())
        {
            buffer.resize(length);
            return buffer;
        }
        buffer.resize(buffer.size() * 2);
        if (buffer.size() > 32768)
            return std::wstring();
    }
}

std::wstring TempUpdateDir()
{
    wchar_t temp[MAX_PATH + 1] = {};
    const DWORD length = ::GetTempPathW(MAX_PATH, temp);
    std::wstring dir = length > 0 ? std::wstring(temp, length) : std::wstring(L".");
    if (!dir.empty() && dir.back() != L'\\' && dir.back() != L'/')
        dir.push_back(L'\\');
    dir += L"aurora-update";
    return dir;
}

bool FileExists(const std::wstring& path)
{
    const DWORD attributes = ::GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

bool WriteWholeFile(const std::wstring& path, const void* data, std::size_t size)
{
    HANDLE file = ::CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
        FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return false;
    const char* cursor = static_cast<const char*>(data);
    std::size_t remaining = size;
    bool ok = true;
    while (remaining > 0)
    {
        const DWORD chunk = static_cast<DWORD>(std::min<std::size_t>(remaining, 1u << 20));
        DWORD written = 0;
        if (!::WriteFile(file, cursor, chunk, &written, nullptr) || written != chunk)
        {
            ok = false;
            break;
        }
        cursor += written;
        remaining -= written;
    }
    if (ok)
        ::FlushFileBuffers(file);
    ::CloseHandle(file);
    return ok;
}

bool ReadWholeFile(const std::wstring& path, std::string& out, std::size_t maxBytes)
{
    std::ifstream file(std::filesystem::path(path), std::ios::binary);
    if (!file)
        return false;
    out.clear();
    char buffer[16384];
    while (file)
    {
        file.read(buffer, sizeof(buffer));
        const std::streamsize got = file.gcount();
        if (got <= 0)
            break;
        out.append(buffer, static_cast<std::size_t>(got));
        if (out.size() > maxBytes)
            return false;
    }
    return true;
}

struct WinHttpHandle
{
    HINTERNET handle = nullptr;
    ~WinHttpHandle()
    {
        if (handle)
            ::WinHttpCloseHandle(handle);
    }
    WinHttpHandle() = default;
    explicit WinHttpHandle(HINTERNET value) : handle(value) {}
    WinHttpHandle(const WinHttpHandle&) = delete;
    WinHttpHandle& operator=(const WinHttpHandle&) = delete;
};

// GET a URL into memory. Never throws, bounded by short timeouts and maxBytes.
bool HttpGet(const std::wstring& url, std::string& out, DWORD& statusCode, std::size_t maxBytes,
    std::atomic<bool>* stopFlag, const std::wstring& userAgent,
    std::function<void(int)> progress = std::function<void(int)>())
{
    out.clear();
    statusCode = 0;
    URL_COMPONENTS parts = {};
    parts.dwStructSize = sizeof(parts);
    wchar_t host[512] = {};
    wchar_t urlPath[4096] = {};
    wchar_t extra[2048] = {};
    parts.lpszHostName = host;
    parts.dwHostNameLength = 511;
    parts.lpszUrlPath = urlPath;
    parts.dwUrlPathLength = 4095;
    parts.lpszExtraInfo = extra;
    parts.dwExtraInfoLength = 2047;
    if (!::WinHttpCrackUrl(url.c_str(), static_cast<DWORD>(url.size()), 0, &parts))
        return false;
    std::wstring requestPath(urlPath, parts.dwUrlPathLength);
    requestPath.append(extra, parts.dwExtraInfoLength);

    WinHttpHandle session(::WinHttpOpen(userAgent.c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session.handle)
        return false;
    ::WinHttpSetTimeouts(session.handle, 3500, 4000, 5000, 6000);
    WinHttpHandle connection(::WinHttpConnect(session.handle, std::wstring(host, parts.dwHostNameLength).c_str(),
        parts.nPort, 0));
    if (!connection.handle)
        return false;
    const DWORD flags = parts.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0;
    WinHttpHandle request(::WinHttpOpenRequest(connection.handle, L"GET", requestPath.c_str(), nullptr,
        WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags));
    if (!request.handle)
        return false;
    const DWORD redirect = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
    ::WinHttpSetOption(request.handle, WINHTTP_OPTION_REDIRECT_POLICY, const_cast<DWORD*>(&redirect), sizeof(redirect));
    const wchar_t* headers = L"User-Agent: Aurora-Updater\r\nAccept: application/vnd.github+json\r\n";
    ::WinHttpAddRequestHeaders(request.handle, headers, static_cast<DWORD>(-1),
        WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);
    if (!::WinHttpSendRequest(request.handle, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0))
        return false;
    if (!::WinHttpReceiveResponse(request.handle, nullptr))
        return false;
    DWORD statusSize = sizeof(statusCode);
    ::WinHttpQueryHeaders(request.handle, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
        WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &statusSize, WINHTTP_NO_HEADER_INDEX);
    if (statusCode != 200)
        return true;

    unsigned long long contentLength = 0;
    wchar_t lengthText[32] = {};
    DWORD lengthSize = sizeof(lengthText);
    if (::WinHttpQueryHeaders(request.handle, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX,
            lengthText, &lengthSize, WINHTTP_NO_HEADER_INDEX))
        contentLength = _wcstoui64(lengthText, nullptr, 10);

    int lastPercent = -1;
    for (;;)
    {
        if (stopFlag && stopFlag->load())
            return false;
        DWORD available = 0;
        if (!::WinHttpQueryDataAvailable(request.handle, &available))
            return false;
        if (available == 0)
            break;
        char buffer[32768];
        DWORD read = 0;
        const DWORD want = std::min<DWORD>(available, static_cast<DWORD>(sizeof(buffer)));
        if (!::WinHttpReadData(request.handle, buffer, want, &read))
            return false;
        if (read == 0)
            break;
        if (out.size() + read > maxBytes)
            return false;
        out.append(buffer, read);
        if (progress && contentLength > 0)
        {
            const int percent = static_cast<int>(std::min<unsigned long long>(100,
                out.size() * 100ull / contentLength));
            if (percent >= lastPercent + 4 || (percent == 100 && lastPercent != 100))
            {
                lastPercent = percent;
                progress(percent);
            }
        }
    }
    return true;
}

std::vector<RawAsset> ParseAssets(const std::string& json)
{
    std::vector<RawAsset> assets;
    std::size_t pos = 0;
    while (true)
    {
        pos = json.find("\"name\"", pos);
        if (pos == std::string::npos)
            break;
        const std::size_t colon = json.find(':', pos + 6);
        if (colon == std::string::npos)
            break;
        const std::size_t q1 = json.find('"', colon + 1);
        if (q1 == std::string::npos)
            break;
        const std::size_t q2 = json.find('"', q1 + 1);
        if (q2 == std::string::npos)
            break;
        RawAsset asset;
        asset.name = json.substr(q1 + 1, q2 - q1 - 1);
        const std::size_t urlKey = json.find("\"browser_download_url\"", q2);
        // Only pair a URL that appears before the next object's name key.
        const std::size_t nextName = json.find("\"name\"", q2 + 1);
        if (urlKey != std::string::npos && (nextName == std::string::npos || urlKey < nextName))
        {
            const std::size_t uColon = json.find(':', urlKey + 22);
            const std::size_t u1 = uColon == std::string::npos ? std::string::npos : json.find('"', uColon + 1);
            const std::size_t u2 = u1 == std::string::npos ? std::string::npos : json.find('"', u1 + 1);
            if (u2 != std::string::npos)
            {
                asset.url = json.substr(u1 + 1, u2 - u1 - 1);
                assets.push_back(asset);
            }
        }
        pos = q2 + 1;
    }
    return assets;
}

int ParseRoundSuffix(const std::string& name, bool* isSha)
{
    if (isSha)
        *isSha = false;
    const std::string prefix = "aurora-round";
    if (name.compare(0, prefix.size(), prefix) != 0)
        return 0;
    std::size_t index = prefix.size();
    if (index >= name.size() || name[index] < '0' || name[index] > '9')
        return 0;
    long value = 0;
    while (index < name.size() && name[index] >= '0' && name[index] <= '9')
    {
        value = value * 10 + (name[index] - '0');
        if (value > 100000)
            return 0;
        ++index;
    }
    const std::string tail = name.substr(index);
    if (tail == ".exe")
        return value > 0 ? static_cast<int>(value) : 0;
    if (tail == ".exe.sha256")
    {
        if (isSha)
            *isSha = true;
        return value > 0 ? static_cast<int>(value) : 0;
    }
    return 0;
}

bool EqualsIgnoreCase(const std::string& a, const std::string& b)
{
    if (a.size() != b.size())
        return false;
    for (std::size_t i = 0; i < a.size(); ++i)
    {
        char ca = a[i];
        char cb = b[i];
        if (ca >= 'A' && ca <= 'Z') ca = static_cast<char>(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = static_cast<char>(cb - 'A' + 'a');
        if (ca != cb)
            return false;
    }
    return true;
}

void SetState(UpdaterCore* core, AuroraUpdateState state, const std::string& status)
{
    std::lock_guard<std::mutex> lock(core->mutex);
    core->state = state;
    core->status = status;
}

// The replace script lives in %TEMP%. It waits for this process to exit
// (move of a running exe fails until then), keeps a .old backup, puts the new
// exe in the same place, and starts it. No config or profile file is touched.
std::wstring BuildReplaceScript(const std::wstring& newExeDir, DWORD pid)
{
    std::wstring path = newExeDir + L"\\apply-" + std::to_wstring(pid) + L".cmd";
    const char* script =
        "@echo off\r\n"
        "setlocal enableextensions\r\n"
        "set \"OLD=%AURORA_UPD_OLD%\"\r\n"
        "set \"NEW=%AURORA_UPD_NEW%\"\r\n"
        "if not defined OLD exit /b 2\r\n"
        "if not defined NEW exit /b 2\r\n"
        "set \"BAK=%OLD%.old\"\r\n"
        "set /a N=0\r\n"
        ":wait\r\n"
        "move /y \"%OLD%\" \"%BAK%\" >nul 2>&1\r\n"
        "if not errorlevel 1 goto moved\r\n"
        "set /a N+=1\r\n"
        "if %N% GEQ 90 exit /b 2\r\n"
        "ping -n 2 127.0.0.1 >nul\r\n"
        "goto wait\r\n"
        ":moved\r\n"
        "move /y \"%NEW%\" \"%OLD%\" >nul 2>&1\r\n"
        "if errorlevel 1 goto rollback\r\n"
        "if defined AURORA_UPD_MARKER (\r\n"
        "  start \"\" \"%OLD%\" --update-verify \"%AURORA_UPD_MARKER%\"\r\n"
        ") else (\r\n"
        "  start \"\" \"%OLD%\" --updated\r\n"
        ")\r\n"
        "exit /b 0\r\n"
        ":rollback\r\n"
        "move /y \"%BAK%\" \"%OLD%\" >nul 2>&1\r\n"
        "exit /b 3\r\n";
    if (!WriteWholeFile(path, script, std::strlen(script)))
        return std::wstring();
    return path;
}

bool DirectoryWritable(const std::wstring& directory)
{
    const std::wstring probe = directory + L"\\aurora-write-probe-" + std::to_wstring(::GetCurrentProcessId()) + L".tmp";
    HANDLE file = ::CreateFileW(probe.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
        FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return false;
    const char byte = 0;
    DWORD written = 0;
    const bool ok = ::WriteFile(file, &byte, 1, &written, nullptr) != 0;
    ::CloseHandle(file);
    ::DeleteFileW(probe.c_str());
    return ok;
}

void WorkerThread(UpdaterCore* core)
{
    struct DoneGuard
    {
        UpdaterCore* core;
        ~DoneGuard() { core->workerDone.store(true); core->cv.notify_all(); }
    } doneGuard{ core };

    std::wstring apiUrl;
    bool testMode = false;
    std::wstring targetExe;
    std::wstring markerFile;
    {
        std::lock_guard<std::mutex> lock(core->mutex);
        if (core->stop)
            return;
        apiUrl = core->apiUrl;
        testMode = core->testMode;
        targetExe = core->targetExe;
        markerFile = core->markerFile;
        core->state = AuroraUpdateChecking;
        core->status = "Checking for updates...";
        core->latestLabel.clear();
        core->availableExeName.clear();
        core->availableExeUrl.clear();
        core->availableShaUrl.clear();
        core->exitRequested = false;
    }

    const std::wstring agent = L"Aurora-Updater/" + std::to_wstring(kAuroraBuildNumber) + L" (Windows)";
    std::string json;
    DWORD statusCode = 0;
    std::atomic<bool> stopAtomic{ false };
    const bool fetched = HttpGet(apiUrl, json, statusCode, kMaxReleaseJson, &stopAtomic, agent,
        std::function<void(int)>());
    {
        std::lock_guard<std::mutex> lock(core->mutex);
        if (core->stop)
            return;
    }
    if (!fetched || statusCode != 200)
    {
        SetState(core, AuroraUpdateFailedOffline, "No connection to the update server.");
        return;
    }

    const AuroraUpdateAsset asset = AuroraUpdaterPickAsset(json);
    if (!AuroraUpdaterIsNewerVersion(asset.version, kAuroraBuildNumber))
    {
        std::lock_guard<std::mutex> lock(core->mutex);
        core->state = AuroraUpdateUpToDate;
        core->status = "You are on the latest version.";
        core->latestLabel = AuroraVersionString();
        return;
    }

    const std::string label = "Round " + std::to_string(asset.version);
    {
        std::lock_guard<std::mutex> lock(core->mutex);
        core->state = AuroraUpdateAvailable;
        core->status = "New version available: " + label;
        core->latestLabel = label;
        core->availableExeName = asset.exeName;
        core->availableExeUrl = asset.exeUrl;
        core->availableShaUrl = asset.shaUrl;
        core->availableTick = ::GetTickCount64();
    }
    core->cv.notify_all();

    // Let the red "New version available" banner show on a visible window
    // before the download starts. When the menu is hidden the worker sleeps
    // here and costs nothing until the menu becomes visible.
    {
        std::unique_lock<std::mutex> lock(core->mutex);
        const ULONGLONG delay = testMode ? kTestBannerDelayMs : kBannerDelayMs;
        for (;;)
        {
            if (core->stop)
                return;
            if (!core->visible)
            {
                core->cv.wait(lock);
                continue;
            }
            const ULONGLONG now = ::GetTickCount64();
            const ULONGLONG elapsed = now >= core->availableTick ? now - core->availableTick : 0;
            if (elapsed >= delay)
                break;
            core->cv.wait_for(lock, std::chrono::milliseconds(60));
        }
        core->state = AuroraUpdateDownloading;
        core->status = "Downloading update...";
    }
    core->cv.notify_all();

    std::string downloaded;
    DWORD downloadStatus = 0;
    const auto progress = [core](int percent)
    {
        std::lock_guard<std::mutex> lock(core->mutex);
        if (core->state == AuroraUpdateDownloading)
            core->status = "Downloading update... " + std::to_string(percent) + "%";
    };
    const bool downloadedOk = HttpGet(Wide(asset.exeUrl), downloaded, downloadStatus, kMaxUpdateExe,
        &stopAtomic, agent, progress);
    {
        std::lock_guard<std::mutex> lock(core->mutex);
        if (core->stop)
            return;
    }
    if (!downloadedOk || downloadStatus != 200 || downloaded.size() < 200000)
    {
        SetState(core, AuroraUpdateFailedOffline, "Download failed. Aurora stays as it is.");
        return;
    }

    // Verify the SHA-256 checksum from the release when one is published.
    std::string expectedHash;
    if (!asset.shaUrl.empty())
    {
        std::string checksumText;
        DWORD shaStatus = 0;
        if (HttpGet(Wide(asset.shaUrl), checksumText, shaStatus, 65536, &stopAtomic, agent,
                std::function<void(int)>()) && shaStatus == 200)
            expectedHash = AuroraUpdaterParseSha256(checksumText);
    }
    if (!expectedHash.empty())
    {
        const std::string actualHash = AuroraUpdaterSha256Hex(downloaded.data(), downloaded.size());
        if (!EqualsIgnoreCase(expectedHash, actualHash))
        {
            SetState(core, AuroraUpdateFailedVerify,
                "Checksum mismatch. Update skipped.");
            return;
        }
    }
    if (downloaded.size() < 2 || downloaded[0] != 'M' || downloaded[1] != 'Z')
    {
        SetState(core, AuroraUpdateFailedVerify, "Update file is not valid.");
        return;
    }

    // Write the new exe into %TEMP%\aurora-update, then replace the running
    // exe in its own folder. A write check in the target folder runs first so
    // a read-only folder fails safely before Aurora exits.
    const std::wstring tempDir = TempUpdateDir();
    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::path(tempDir), ec);
    const std::wstring newExePath = tempDir + L"\\" + Wide(asset.exeName);
    if (!WriteWholeFile(newExePath, downloaded.data(), downloaded.size()))
    {
        SetState(core, AuroraUpdateFailedWrite, "Could not save the update file.");
        return;
    }
    const std::wstring oldExePath = testMode ? targetExe : CurrentExePath();
    if (oldExePath.empty())
    {
        SetState(core, AuroraUpdateFailedWrite, "Could not find the Aurora program file.");
        return;
    }
    const std::filesystem::path oldPath(oldExePath);
    const std::wstring oldDir = oldPath.parent_path().wstring();
    if (!DirectoryWritable(oldDir))
    {
        ::DeleteFileW(newExePath.c_str());
        SetState(core, AuroraUpdateFailedWrite, "Cannot write next to Aurora.");
        return;
    }

    const DWORD pid = ::GetCurrentProcessId();
    const std::wstring scriptPath = BuildReplaceScript(tempDir, pid);
    if (scriptPath.empty())
    {
        ::DeleteFileW(newExePath.c_str());
        SetState(core, AuroraUpdateFailedWrite, "Could not prepare the update.");
        return;
    }

    ::SetEnvironmentVariableW(L"AURORA_UPD_OLD", oldExePath.c_str());
    ::SetEnvironmentVariableW(L"AURORA_UPD_NEW", newExePath.c_str());
    if (testMode && !markerFile.empty())
        ::SetEnvironmentVariableW(L"AURORA_UPD_MARKER", markerFile.c_str());
    else
        ::SetEnvironmentVariableW(L"AURORA_UPD_MARKER", nullptr);

    wchar_t comSpec[MAX_PATH + 1] = {};
    if (::GetEnvironmentVariableW(L"ComSpec", comSpec, MAX_PATH) == 0)
        wcscpy_s(comSpec, L"cmd.exe");
    std::wstring command = std::wstring(L"\"") + comSpec + L"\" /d /s /c \"\"" + scriptPath + L"\"\"";
    std::vector<wchar_t> commandLine(command.begin(), command.end());
    commandLine.push_back(L'\0');
    STARTUPINFOW startup = {};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process = {};
    const BOOL launched = ::CreateProcessW(nullptr, commandLine.data(), nullptr, nullptr, FALSE,
        CREATE_NO_WINDOW, nullptr, oldDir.c_str(), &startup, &process);
    if (!launched)
    {
        ::DeleteFileW(scriptPath.c_str());
        ::DeleteFileW(newExePath.c_str());
        SetState(core, AuroraUpdateFailedWrite, "Could not start the update.");
        return;
    }
    ::CloseHandle(process.hThread);
    ::CloseHandle(process.hProcess);

    {
        std::lock_guard<std::mutex> lock(core->mutex);
        core->state = AuroraUpdateInstalling;
        core->status = "Installing update...";
        core->exitRequested = true;
    }
    core->cv.notify_all();
}

} // namespace

const char* AuroraVersionString()
{
    return "Round 31";
}

AuroraUpdateState AuroraUpdaterGetState()
{
    if (!g_core)
        return AuroraUpdateDisabled;
    std::lock_guard<std::mutex> lock(g_core->mutex);
    return g_core->state;
}

std::string AuroraUpdaterStatusText()
{
    if (!g_core)
        return "Updates are not available in this mode.";
    std::lock_guard<std::mutex> lock(g_core->mutex);
    return g_core->status;
}

std::string AuroraUpdaterLatestLabel()
{
    if (!g_core)
        return std::string();
    std::lock_guard<std::mutex> lock(g_core->mutex);
    return g_core->latestLabel;
}

bool AuroraUpdaterBannerActive()
{
    if (!g_core)
        return false;
    std::lock_guard<std::mutex> lock(g_core->mutex);
    return g_core->state == AuroraUpdateAvailable || g_core->state == AuroraUpdateDownloading
        || g_core->state == AuroraUpdateInstalling;
}

bool AuroraUpdaterShouldExitNow()
{
    if (!g_core)
        return false;
    std::lock_guard<std::mutex> lock(g_core->mutex);
    return g_core->exitRequested;
}

void AuroraUpdaterInit(bool visible, bool autoCheck)
{
    UpdaterCore* core = Core();
    std::thread previous;
    {
        std::lock_guard<std::mutex> lock(core->mutex);
        if (core->worker.joinable() && !core->workerDone.load())
            return;
        if (core->worker.joinable())
            previous = std::move(core->worker);
    }
    if (previous.joinable())
        previous.join();

    // Remove the previous exe backup left by an earlier silent update.
    const std::wstring exe = CurrentExePath();
    if (!exe.empty())
    {
        const std::wstring backup = exe + L".old";
        if (FileExists(backup))
            ::DeleteFileW(backup.c_str());
    }

    bool startWorker = false;
    {
        std::lock_guard<std::mutex> lock(core->mutex);
        core->stop = false;
        core->testMode = false;
        core->targetExe.clear();
        core->markerFile.clear();
        core->exitRequested = false;
        core->visible = visible;
        core->state = AuroraUpdateIdle;
        core->status = "Not checked yet.";
        core->latestLabel.clear();
        core->availableExeUrl.clear();
        core->availableShaUrl.clear();
        core->availableExeName.clear();
        if (autoCheck)
        {
            core->state = AuroraUpdateChecking;
            core->status = "Checking for updates...";
            core->workerDone.store(false);
            core->worker = std::thread(WorkerThread, core);
            startWorker = true;
        }
    }
    (void)startWorker;
}

void AuroraUpdaterShutdown()
{
    UpdaterCore* core = g_core;
    if (!core)
        return;
    std::thread toJoin;
    {
        std::lock_guard<std::mutex> lock(core->mutex);
        core->stop = true;
        core->cv.notify_all();
    }
    const ULONGLONG start = ::GetTickCount64();
    while (!core->workerDone.load() && ::GetTickCount64() - start < 900)
        ::Sleep(10);
    {
        std::lock_guard<std::mutex> lock(core->mutex);
        if (core->worker.joinable() && core->workerDone.load())
            toJoin = std::move(core->worker);
        else if (core->worker.joinable())
            core->worker.detach();
    }
    if (toJoin.joinable())
        toJoin.join();
}

void AuroraUpdaterSetVisible(bool visible)
{
    UpdaterCore* core = g_core;
    if (!core)
        return;
    {
        std::lock_guard<std::mutex> lock(core->mutex);
        if (core->visible == visible)
            return;
        core->visible = visible;
    }
    core->cv.notify_all();
}

void AuroraUpdaterTick()
{
    UpdaterCore* core = g_core;
    if (!core)
        return;
    // Wake the worker once the banner has been visible long enough. This is
    // only called while the window is drawn, so hidden mode has no cost.
    bool wake = false;
    {
        std::lock_guard<std::mutex> lock(core->mutex);
        wake = core->visible && core->state == AuroraUpdateAvailable;
    }
    if (wake)
        core->cv.notify_all();
}

bool AuroraUpdaterCheckNow()
{
    UpdaterCore* core = g_core;
    if (!core)
        return false;
    std::thread previous;
    {
        std::lock_guard<std::mutex> lock(core->mutex);
        if (core->state == AuroraUpdateChecking || core->state == AuroraUpdateDownloading
            || core->state == AuroraUpdateInstalling)
            return false;
        if (core->state == AuroraUpdateAvailable)
        {
            core->availableTick = ::GetTickCount64();
            core->cv.notify_all();
            return true;
        }
        if (core->state == AuroraUpdateUpToDate || core->state == AuroraUpdateFailedOffline
            || core->state == AuroraUpdateFailedVerify || core->state == AuroraUpdateFailedWrite
            || core->state == AuroraUpdateIdle)
        {
            if (core->worker.joinable() && !core->workerDone.load())
                return false;
            if (core->worker.joinable())
                previous = std::move(core->worker);
            core->latestLabel.clear();
        }
        else
        {
            return false;
        }
    }
    if (previous.joinable())
        previous.join();
    {
        std::lock_guard<std::mutex> lock(core->mutex);
        if (core->stop)
            return false;
        core->state = AuroraUpdateChecking;
        core->status = "Checking for updates...";
        core->workerDone.store(false);
        core->worker = std::thread(WorkerThread, core);
    }
    core->cv.notify_all();
    return true;
}

void AuroraUpdaterCapturePreview(int version)
{
    UpdaterCore* core = Core();
    std::lock_guard<std::mutex> lock(core->mutex);
    if (version > 0)
    {
        core->state = AuroraUpdateAvailable;
        core->latestLabel = "Round " + std::to_string(version);
        core->status = "New version available: Round " + std::to_string(version);
        core->availableTick = ::GetTickCount64();
        core->visible = true;
    }
    else if (core->state == AuroraUpdateAvailable)
    {
        core->state = AuroraUpdateIdle;
        core->latestLabel.clear();
        core->status = "Not checked yet.";
    }
}

int AuroraUpdaterRunTest(const std::wstring& apiUrl, const std::wstring& targetExe,
    const std::wstring& markerFile)
{
    UpdaterCore* core = Core();
    {
        std::lock_guard<std::mutex> lock(core->mutex);
        core->stop = false;
        core->testMode = true;
        core->apiUrl = apiUrl;
        core->targetExe = targetExe;
        core->markerFile = markerFile;
        core->visible = true;
        core->exitRequested = false;
        core->workerDone.store(false);
        core->state = AuroraUpdateChecking;
        core->status = "Checking for updates...";
        core->worker = std::thread(WorkerThread, core);
    }
    core->cv.notify_all();
    const ULONGLONG start = ::GetTickCount64();
    for (;;)
    {
        ::Sleep(25);
        bool exitNow = false;
        bool done = false;
        AuroraUpdateState state = AuroraUpdateIdle;
        {
            std::lock_guard<std::mutex> lock(core->mutex);
            exitNow = core->exitRequested;
            done = core->workerDone.load();
            state = core->state;
        }
        if (exitNow)
        {
            if (core->worker.joinable())
                core->worker.join();
            return 0;
        }
        if (done)
        {
            if (core->worker.joinable())
                core->worker.join();
            std::printf("update-test state %d: %s\n", static_cast<int>(state), AuroraUpdaterStatusText().c_str());
            std::fflush(stdout);
            return 3;
        }
        if (::GetTickCount64() - start > 30000)
        {
            {
                std::lock_guard<std::mutex> lock(core->mutex);
                core->stop = true;
            }
            core->cv.notify_all();
            if (core->worker.joinable())
                core->worker.join();
            std::printf("update-test timeout\n");
            std::fflush(stdout);
            return 4;
        }
    }
}

// ---------------------------------------------------------------------------
// Pure helpers
// ---------------------------------------------------------------------------

int AuroraUpdaterVersionFromAssetName(const std::string& name)
{
    bool isSha = false;
    const int version = ParseRoundSuffix(name, &isSha);
    return isSha ? 0 : version;
}

bool AuroraUpdaterIsNewerVersion(int candidate, int current)
{
    return candidate > 0 && candidate > current;
}

AuroraUpdateAsset AuroraUpdaterPickAsset(const std::string& releaseJson)
{
    AuroraUpdateAsset result;
    const std::vector<RawAsset> assets = ParseAssets(releaseJson);
    for (const RawAsset& raw : assets)
    {
        bool isSha = false;
        const int version = ParseRoundSuffix(raw.name, &isSha);
        if (!isSha && version > result.version)
        {
            result.version = version;
            result.exeName = raw.name;
            result.exeUrl = raw.url;
            result.shaName.clear();
            result.shaUrl.clear();
        }
    }
    if (result.version > 0)
    {
        const std::string wantedSha = result.exeName + ".sha256";
        for (const RawAsset& raw : assets)
        {
            if (raw.name == wantedSha)
            {
                result.shaName = raw.name;
                result.shaUrl = raw.url;
                break;
            }
        }
    }
    return result;
}

std::string AuroraUpdaterParseSha256(const std::string& checksumText)
{
    std::string hex;
    for (const char c : checksumText)
    {
        const bool isHex = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
        if (isHex)
        {
            hex.push_back(c >= 'A' && c <= 'F' ? static_cast<char>(c - 'A' + 'a') : c);
            if (hex.size() == 64)
                return hex;
        }
        else
        {
            hex.clear();
        }
    }
    return std::string();
}

std::string AuroraUpdaterSha256Hex(const void* data, std::size_t size)
{
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    if (::BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0)
        return std::string();
    std::string result;
    DWORD objectLength = 0;
    DWORD hashLength = 0;
    DWORD received = 0;
    if (::BCryptGetProperty(algorithm, BCRYPT_OBJECT_LENGTH,
            reinterpret_cast<PUCHAR>(&objectLength), sizeof(objectLength), &received, 0) >= 0
        && ::BCryptGetProperty(algorithm, BCRYPT_HASH_LENGTH,
            reinterpret_cast<PUCHAR>(&hashLength), sizeof(hashLength), &received, 0) >= 0
        && hashLength > 0 && hashLength <= 64)
    {
        std::vector<UCHAR> object(objectLength);
        UCHAR digest[64] = {};
        BCRYPT_HASH_HANDLE hash = nullptr;
        bool ok = ::BCryptCreateHash(algorithm, &hash, object.data(), objectLength, nullptr, 0, 0) >= 0;
        if (ok)
        {
            const UCHAR* bytes = static_cast<const UCHAR*>(data);
            std::size_t offset = 0;
            while (ok && offset < size)
            {
                const ULONG chunk = static_cast<ULONG>(std::min<std::size_t>(size - offset, 1u << 24));
                ok = ::BCryptHashData(hash, const_cast<PUCHAR>(bytes + offset), chunk, 0) >= 0;
                offset += chunk;
            }
            if (ok)
                ok = ::BCryptFinishHash(hash, digest, hashLength, 0) >= 0;
            ::BCryptDestroyHash(hash);
        }
        if (ok)
        {
            static const char* digits = "0123456789abcdef";
            result.reserve(hashLength * 2);
            for (DWORD i = 0; i < hashLength; ++i)
            {
                result.push_back(digits[digest[i] >> 4]);
                result.push_back(digits[digest[i] & 0x0F]);
            }
        }
    }
    ::BCryptCloseAlgorithmProvider(algorithm, 0);
    return result;
}

bool AuroraUpdaterLooksLikeExe(const std::string& path)
{
    const std::wstring wide = Wide(path);
    std::error_code ec;
    const unsigned long long size = std::filesystem::file_size(std::filesystem::path(wide), ec);
    if (ec || size < 200000)
        return false;
    std::ifstream file(std::filesystem::path(wide), std::ios::binary);
    char header[2] = {};
    file.read(header, 2);
    return file.gcount() == 2 && header[0] == 'M' && header[1] == 'Z';
}
