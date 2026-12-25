#pragma once
// Round 24: silent auto updater.
// Checks the GitHub release aurora-latest once at startup on a worker thread,
// turns the menu top red with "New version available" when a newer build
// exists, then downloads, verifies and replaces the running exe silently in
// the same folder. Settings, autosave and profiles live beside the exe and are
// never touched by the replace. Failures stay quiet and never block the UI.

#include <cstddef>
#include <string>

constexpr int kAuroraBuildNumber = 24;

const char* AuroraVersionString();

enum AuroraUpdateState
{
    AuroraUpdateDisabled = 0,
    AuroraUpdateIdle,
    AuroraUpdateChecking,
    AuroraUpdateUpToDate,
    AuroraUpdateAvailable,
    AuroraUpdateDownloading,
    AuroraUpdateInstalling,
    AuroraUpdateFailedOffline,
    AuroraUpdateFailedVerify,
    AuroraUpdateFailedWrite
};

// Lifecycle. Init starts the one startup check when autoCheck is true.
void AuroraUpdaterInit(bool visible, bool autoCheck);
void AuroraUpdaterShutdown();
void AuroraUpdaterSetVisible(bool visible);
void AuroraUpdaterTick();
bool AuroraUpdaterShouldExitNow();

// UI queries (thread safe).
bool AuroraUpdaterBannerActive();
AuroraUpdateState AuroraUpdaterGetState();
std::string AuroraUpdaterStatusText();
std::string AuroraUpdaterLatestLabel();
bool AuroraUpdaterCheckNow();
void AuroraUpdaterCapturePreview(int version);

// Pure helpers, covered by the self-test.
struct AuroraUpdateAsset
{
    int version = 0;
    std::string exeName;
    std::string exeUrl;
    std::string shaName;
    std::string shaUrl;
};
int AuroraUpdaterVersionFromAssetName(const std::string& name);
bool AuroraUpdaterIsNewerVersion(int candidate, int current);
AuroraUpdateAsset AuroraUpdaterPickAsset(const std::string& releaseJson);
std::string AuroraUpdaterParseSha256(const std::string& checksumText);
std::string AuroraUpdaterSha256Hex(const void* data, std::size_t size);
bool AuroraUpdaterLooksLikeExe(const std::string& path);

// End-to-end replace proof used by CI (--update-test).
int AuroraUpdaterRunTest(const std::wstring& apiUrl, const std::wstring& targetExe,
    const std::wstring& markerFile);
