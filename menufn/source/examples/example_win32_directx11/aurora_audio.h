#pragma once

#include <string>
#include <vector>

// Central audio manager. Loads the selected WAV sounds from <exe>/sounds once,
// keeps decoded buffers, mixes on a dedicated worker with preallocated buffers,
// and supports pitch without extra copies. Playback is asynchronous.

struct AuroraFeatureSoundSettings
{
    bool onEnabled = true;
    bool offEnabled = true;
    int soundIndex = -1;       // legacy single cue index (-1 = default "Select 1")
    bool pitchVariation = false; // kept for old config files, ignored: pitch is fixed per action
    int pitchSemitones = 3;      // kept for old config files, ignored
    bool useBeep = false;      // classic high/low beep instead of a sample
    int onSoundIndex = -1;     // Round 21: sound for the On cue (-1 = "Select 1")
    int offSoundIndex = -1;    // Round 21: sound for the Off cue (-1 = "Select 1")
};

enum AuroraSoundFeature : int
{
    AuroraSoundFeatureDragEdit = 0,
    AuroraSoundFeatureEditStyle,
    AuroraSoundFeatureRapidEdit,
    AuroraSoundFeaturePickup,
    AuroraSoundFeatureAutoBuild,
    AuroraSoundFeatureWallRetake,
    AuroraSoundFeaturePrefire,
    AuroraSoundFeatureCount
};

bool AuroraAudioInit();
void AuroraAudioShutdown();

const std::vector<std::string>& AuroraSoundNames();
// Round 19: embedded sound resources and cue tracking.
int AuroraAudioEmbeddedResourceCount();
const char* AuroraAudioEmbeddedResourceName(int index);
int AuroraAudioSoundIndex(const char* displayName);
const char* AuroraAudioLastCueName();
unsigned long long AuroraAudioCueSerial();
bool AuroraAudioLastCueHover();
void AuroraAudioPlay(int index, float gain = 1.0f, bool hover = false, bool announce = true);
void AuroraAudioPlayPitched(int index, float gain, float pitchRatio, bool hover = false, bool announce = true);
void AuroraAudioPlayBeep(bool on);
void AuroraAudioPlayTone(float frequencyHz, int milliseconds, float gain);
void AuroraAudioSetVolume(float volume01);
float AuroraAudioGetVolume();
void AuroraAudioSetMuted(bool muted);
bool AuroraAudioMuted();
bool AuroraAudioDeviceReady();

// Diagnostics used by the self-test.
//  - AuditSamples measures DC offset, peak level and clipped frames over every
//    loaded cue.
//  - OutputIdle reports whether the wave device is closed while muted.
//  - MixerSilentWhenMuted fills one mix block while muted and checks that it is
//    digital silence (every sample exactly zero).
struct AuroraAudioAudit
{
    int samples = 0;
    float peak = 0.f;
    float dc = 0.f;
    int clipped = 0;
};
AuroraAudioAudit AuroraAudioAuditSamples();
bool AuroraAudioOutputIdle();
bool AuroraAudioMixerSilentWhenMuted();

AuroraFeatureSoundSettings AuroraAudioGetFeatureSound(int feature);
void AuroraAudioSetFeatureSound(int feature, const AuroraFeatureSoundSettings& settings);
void AuroraAudioFeatureState(int feature, bool on);
// Cues fired by engine state changes stay silent while configs/profiles load.
void AuroraAudioSetCuesSuppressed(bool suppressed);
void AuroraAudioCue(int feature, bool on);
// Round 21: fixed pitch per action. On always plays higher than Off.
constexpr int kAuroraOnSemitones = 3;
constexpr int kAuroraOffSemitones = -3;
