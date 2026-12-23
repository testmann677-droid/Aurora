#include "aurora_audio.h"

#include <windows.h>
#include <mmsystem.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <thread>
#include <vector>

// Audio design notes
//  - Decoded sounds stay in RAM as 48 kHz stereo int16. Nothing is allocated
//    while the mixer runs: the mix buffer and the voice pool are fixed arrays.
//  - Pitch is a per-voice playback rate, so one decoded buffer serves every
//    pitch without copies.
//  - Voices fade in and out; nothing is ever cut mid-sample, which is what made
//    crowded hovers click and sound like static.
//  - When the menu is minimized or hidden the stream is muted and every voice
//    is dropped, so nothing keeps playing in the background.

namespace
{
constexpr int kSampleRate = 48000;
constexpr int kChannels = 2;
constexpr int kBlockFrames = 512;
constexpr int kBufferCount = 3;
constexpr int kMaxVoices = 12;
constexpr int kFadeInSamples = 64;
constexpr int kFadeOutSamples = 384;
constexpr int kStopFadeSamples = 360; // ~7.5 ms release when a voice is stolen

struct Sound
{
    std::string display;
    std::vector<int16_t> samples; // stereo, 48 kHz
};

struct Voice
{
    bool active = false;
    bool stopping = false;
    bool hover = false;
    bool tone = false;
    int sound = -1;
    double position = 0.0;
    float rate = 1.f;
    float gain = 1.f;
    int stopFade = 0;
    unsigned long long serial = 0;
    // Tone voices (classic beep)
    double phase = 0.0;
    double phaseStep = 0.0;
    int samplesLeft = 0;
    int samplesTotal = 0;
};

std::vector<Sound> g_sounds;
std::vector<std::string> g_names;
std::mutex g_mutex;
Voice g_voices[kMaxVoices];
unsigned long long g_serial = 0;
float g_mix[kBlockFrames * kChannels] = {};
AuroraFeatureSoundSettings g_featureSounds[AuroraSoundFeatureCount];

struct EmbeddedSoundResource
{
    const wchar_t* resource;
    const char* name;
};

// Named RCDATA resources compiled into the exe (see aurora.rc). The standalone
// exe always has these cues, with no files beside it.
const EmbeddedSoundResource kEmbeddedSounds[] = {
    { L"AURORA_SOUND_CANCEL_1", "Cancel 1" },
    { L"AURORA_SOUND_CANCEL_2", "Cancel 2" },
    { L"AURORA_SOUND_CURSOR_1", "Cursor 1" },
    { L"AURORA_SOUND_CURSOR_2", "Cursor 2" },
    { L"AURORA_SOUND_CURSOR_3", "Cursor 3" },
    { L"AURORA_SOUND_CURSOR_4", "Cursor 4" },
    { L"AURORA_SOUND_CURSOR_5", "Cursor 5" },
    { L"AURORA_SOUND_ERROR_1", "Error 1" },
    { L"AURORA_SOUND_POPUP_CLOSE_1", "Popup Close 1" },
    { L"AURORA_SOUND_POPUP_OPEN_1", "Popup Open 1" },
    { L"AURORA_SOUND_SELECT_1", "Select 1" },
    { L"AURORA_SOUND_SELECT_2", "Select 2" },
    { L"AURORA_SOUND_SWIPE_1", "Swipe 1" },
    { L"AURORA_SOUND_SWIPE_2", "Swipe 2" }
};
constexpr int kEmbeddedSoundCount = static_cast<int>(sizeof(kEmbeddedSounds) / sizeof(kEmbeddedSounds[0]));

std::atomic<unsigned long long> g_cueSerial{ 0 };
std::atomic<int> g_lastCueSound{ -1 };
std::atomic<bool> g_lastCueHover{ false };

std::atomic<float> g_volume{ 0.65f };
std::atomic<bool> g_muted{ true };
std::atomic<bool> g_deviceReady{ false };
std::atomic<bool> g_running{ false };
std::thread g_thread;
HWAVEOUT g_waveOut = nullptr;
HANDLE g_bufferEvent = nullptr;
HANDLE g_wakeEvent = nullptr;
std::atomic<bool> g_deviceOpen{ false };
WAVEHDR g_headers[kBufferCount] = {};
int16_t g_buffers[kBufferCount][kBlockFrames * kChannels] = {};

std::filesystem::path AuroraExecutableFolder()
{
    wchar_t path[MAX_PATH] = {};
    const DWORD length = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (length == 0 || length >= MAX_PATH)
        return std::filesystem::path(L".");
    return std::filesystem::path(path).parent_path();
}

std::string TrimSpaces(const std::string& text)
{
    size_t first = 0;
    size_t last = text.size();
    while (first < last && (text[first] == ' ' || text[first] == '\t'))
        ++first;
    while (last > first && (text[last - 1] == ' ' || text[last - 1] == '\t'))
        --last;
    return text.substr(first, last - first);
}

std::string PrettifySoundName(const std::string& stem)
{
    std::string base = stem;
    // Sample packs prefix files with "12345__author__name". Keep only the name.
    std::vector<std::string> parts;
    size_t start = 0;
    while (start <= base.size())
    {
        const size_t next = base.find("__", start);
        if (next == std::string::npos)
        {
            parts.push_back(base.substr(start));
            break;
        }
        parts.push_back(base.substr(start, next - start));
        start = next + 2;
    }
    const bool firstNumeric = !parts.empty() && !parts[0].empty()
        && std::all_of(parts[0].begin(), parts[0].end(), [](unsigned char c) { return c >= '0' && c <= '9'; });
    if (firstNumeric && parts.size() >= 2)
        base = parts.back();

    // Pack files are "JDSherbert - Ultimate UI SFX Pack - Select - 1".
    const std::string packPrefix = "JDSherbert - Ultimate UI SFX Pack - ";
    if (base.rfind(packPrefix, 0) == 0)
        base = base.substr(packPrefix.size());

    std::string cleaned;
    cleaned.reserve(base.size());
    bool lastWasSpace = false;
    for (unsigned char raw : base)
    {
        const char c = static_cast<char>(raw);
        const bool separator = c == '_' || c == '-' || c == '.' || c == ' ';
        if (separator)
        {
            if (!cleaned.empty() && !lastWasSpace)
            {
                cleaned.push_back(' ');
                lastWasSpace = true;
            }
            continue;
        }
        cleaned.push_back(c);
        lastWasSpace = false;
    }
    cleaned = TrimSpaces(cleaned);

    std::string titled;
    titled.reserve(cleaned.size());
    bool capitalize = true;
    for (char c : cleaned)
    {
        if (c == ' ')
        {
            titled.push_back(c);
            capitalize = true;
            continue;
        }
        unsigned char uc = static_cast<unsigned char>(c);
        if (capitalize && uc >= 'a' && uc <= 'z')
            uc = static_cast<unsigned char>(uc - 'a' + 'A');
        else if (!capitalize && uc >= 'A' && uc <= 'Z')
            uc = static_cast<unsigned char>(uc - 'A' + 'a');
        titled.push_back(static_cast<char>(uc));
        capitalize = false;
    }
    if (titled.empty())
        titled = "Untitled";
    return titled;
}

uint32_t ReadU32(const std::vector<uint8_t>& data, size_t offset)
{
    if (offset + 4 > data.size()) return 0;
    return static_cast<uint32_t>(data[offset]) | (static_cast<uint32_t>(data[offset + 1]) << 8)
        | (static_cast<uint32_t>(data[offset + 2]) << 16) | (static_cast<uint32_t>(data[offset + 3]) << 24);
}

uint16_t ReadU16(const std::vector<uint8_t>& data, size_t offset)
{
    if (offset + 2 > data.size()) return 0;
    return static_cast<uint16_t>(data[offset] | (data[offset + 1] << 8));
}

// Decodes PCM (8/16/24/32-bit), IEEE float (32-bit) and EXTENSIBLE PCM/float.
bool LoadWavBytes(const std::vector<uint8_t>& bytes, std::vector<int16_t>& output)
{
    if (bytes.size() < 44 || std::memcmp(bytes.data(), "RIFF", 4) != 0 || std::memcmp(bytes.data() + 8, "WAVE", 4) != 0)
        return false;

    uint16_t format = 0;
    uint16_t channels = 0;
    uint32_t sampleRate = 0;
    uint16_t bits = 0;
    size_t dataOffset = 0;
    size_t dataSize = 0;

    size_t offset = 12;
    while (offset + 8 <= bytes.size())
    {
        const uint32_t chunkSize = ReadU32(bytes, offset + 4);
        const size_t payload = offset + 8;
        if (std::memcmp(bytes.data() + offset, "fmt ", 4) == 0 && chunkSize >= 16 && payload + 16 <= bytes.size())
        {
            format = ReadU16(bytes, payload);
            channels = ReadU16(bytes, payload + 2);
            sampleRate = ReadU32(bytes, payload + 4);
            bits = ReadU16(bytes, payload + 14);
            if (format == 0xFFFE && chunkSize >= 40 && payload + 26 <= bytes.size())
            {
                const uint16_t subFormat = ReadU16(bytes, payload + 24);
                if (subFormat == 1 || subFormat == 3)
                    format = subFormat;
            }
        }
        else if (std::memcmp(bytes.data() + offset, "data", 4) == 0)
        {
            dataOffset = payload;
            dataSize = std::min<size_t>(chunkSize, bytes.size() > payload ? bytes.size() - payload : 0);
        }
        offset = payload + chunkSize + (chunkSize & 1u);
    }

    const bool pcm = format == 1 && (bits == 8 || bits == 16 || bits == 24 || bits == 32);
    const bool ieeeFloat = format == 3 && bits == 32;
    if ((!pcm && !ieeeFloat) || channels == 0 || channels > 8 || sampleRate == 0 || dataSize == 0)
        return false;

    const size_t bytesPerSample = bits / 8;
    const size_t frames = dataSize / (bytesPerSample * channels);
    if (frames == 0)
        return false;

    const uint8_t* raw = bytes.data() + dataOffset;
    auto readSample = [&](size_t frame, size_t channel) -> float
    {
        const size_t index = (frame * channels + channel) * bytesPerSample;
        if (dataOffset + index + bytesPerSample > bytes.size())
            return 0.f;
        if (ieeeFloat)
        {
            float v = 0.f;
            std::memcpy(&v, raw + index, 4);
            return v;
        }
        switch (bits)
        {
        case 8:
            return (static_cast<int>(raw[index]) - 128) / 128.f;
        case 16:
        {
            const int16_t v = static_cast<int16_t>(ReadU16(bytes, dataOffset + index));
            return v / 32768.f;
        }
        case 24:
        {
            int32_t v = static_cast<int32_t>(raw[index]) | (static_cast<int32_t>(raw[index + 1]) << 8) | (static_cast<int32_t>(raw[index + 2]) << 16);
            if (v & 0x800000) v |= 0xFF000000;
            return v / 8388608.f;
        }
        case 32:
        {
            const int32_t v = static_cast<int32_t>(ReadU32(bytes, dataOffset + index));
            return static_cast<float>(v / 2147483648.0);
        }
        default:
            return 0.f;
        }
    };

    const double ratio = static_cast<double>(sampleRate) / static_cast<double>(kSampleRate);
    const size_t outFrames = static_cast<size_t>(frames / ratio);
    output.assign(outFrames * kChannels, 0);
    const size_t leftChannel = 0;
    const size_t rightChannel = channels > 1 ? 1 : 0;
    for (size_t i = 0; i < outFrames; ++i)
    {
        const double source = static_cast<double>(i) * ratio;
        const size_t i0 = static_cast<size_t>(source);
        const size_t i1 = std::min(i0 + 1, frames - 1);
        const float t = static_cast<float>(source - static_cast<double>(i0));
        const float left = readSample(i0, leftChannel) * (1.f - t) + readSample(i1, leftChannel) * t;
        const float right = readSample(i0, rightChannel) * (1.f - t) + readSample(i1, rightChannel) * t;
        output[i * 2] = static_cast<int16_t>(std::clamp(left, -1.f, 1.f) * 32767.f);
        output[i * 2 + 1] = static_cast<int16_t>(std::clamp(right, -1.f, 1.f) * 32767.f);
    }
    if (output.empty())
        return false;
    // Clean every decoded cue so the mixer never passes DC hum or clipped
    // peaks: subtract the mean (removes the DC offset) and leave 1 dB of
    // headroom below full scale.
    int64_t sum = 0;
    for (int16_t v : output)
        sum += v;
    const int mean = static_cast<int>(sum / static_cast<int64_t>(output.size()));
    int peak = 0;
    for (int16_t& v : output)
    {
        int c = static_cast<int>(v) - mean;
        if (c > 32767) c = 32767;
        if (c < -32768) c = -32768;
        v = static_cast<int16_t>(c);
        const int a = c < 0 ? -c : c;
        if (a > peak)
            peak = a;
    }
    if (peak > 29200)
    {
        const float scale = 29200.f / static_cast<float>(peak);
        for (int16_t& v : output)
            v = static_cast<int16_t>(static_cast<float>(v) * scale);
    }
    return true;
}

void FillBuffer(int16_t* buffer)
{
    std::memset(g_mix, 0, sizeof(g_mix));
    const float master = g_muted.load(std::memory_order_relaxed) ? 0.f : g_volume.load(std::memory_order_relaxed);

    {
        std::lock_guard<std::mutex> lock(g_mutex);
        if (master <= 0.f)
        {
            // Muted or zero volume: drop every voice so nothing resumes late.
            for (Voice& voice : g_voices)
                voice.active = false;
        }
        else
        {
            for (Voice& voice : g_voices)
            {
                if (!voice.active)
                    continue;
                if (voice.tone)
                {
                    for (int i = 0; i < kBlockFrames; ++i)
                    {
                        if (voice.samplesLeft <= 0)
                        {
                            voice.active = false;
                            break;
                        }
                        const float fadeIn = std::min(1.f, static_cast<float>(voice.samplesTotal - voice.samplesLeft) / 96.f);
                        const float fadeOut = std::min(1.f, static_cast<float>(voice.samplesLeft) / 240.f);
                        const float s = static_cast<float>(std::sin(voice.phase)) * 0.34f * voice.gain * master * fadeIn * fadeOut;
                        g_mix[i * 2] += s;
                        g_mix[i * 2 + 1] += s;
                        voice.phase += voice.phaseStep;
                        --voice.samplesLeft;
                    }
                    continue;
                }
                if (voice.sound < 0 || voice.sound >= static_cast<int>(g_sounds.size()))
                {
                    voice.active = false;
                    continue;
                }
                const std::vector<int16_t>& samples = g_sounds[voice.sound].samples;
                const size_t total = samples.size() / 2;
                if (total < 2)
                {
                    voice.active = false;
                    continue;
                }
                for (int i = 0; i < kBlockFrames; ++i)
                {
                    if (voice.stopping)
                    {
                        if (voice.stopFade <= 0)
                        {
                            voice.active = false;
                            break;
                        }
                    }
                    if (voice.position >= static_cast<double>(total - 1))
                    {
                        voice.active = false;
                        break;
                    }
                    const size_t i0 = static_cast<size_t>(voice.position);
                    const float frac = static_cast<float>(voice.position - static_cast<double>(i0));
                    const int16_t* p0 = &samples[i0 * 2];
                    const int16_t* p1 = p0 + 2;
                    const float l = (p0[0] + (p1[0] - p0[0]) * frac) / 32768.f;
                    const float r = (p0[1] + (p1[1] - p0[1]) * frac) / 32768.f;
                    const float fadeIn = voice.position < kFadeInSamples
                        ? static_cast<float>(voice.position) / static_cast<float>(kFadeInSamples) : 1.f;
                    const double remain = static_cast<double>(total) - voice.position;
                    const float fadeOut = remain < kFadeOutSamples
                        ? static_cast<float>(remain) / static_cast<float>(kFadeOutSamples) : 1.f;
                    float stopFade = 1.f;
                    if (voice.stopping)
                    {
                        stopFade = static_cast<float>(voice.stopFade) / static_cast<float>(std::max(1, kStopFadeSamples));
                        --voice.stopFade;
                    }
                    const float g = master * voice.gain * fadeIn * fadeOut * stopFade;
                    g_mix[i * 2] += l * g;
                    g_mix[i * 2 + 1] += r * g;
                    voice.position += static_cast<double>(voice.rate);
                }
            }
        }
    }

    for (int i = 0; i < kBlockFrames * kChannels; ++i)
    {
        // Gentle soft limiter: transparent for normal levels and never harsh
        // when several cues overlap.
        float value = g_mix[i];
        value = value / (1.f + 0.22f * std::fabs(value));
        buffer[i] = static_cast<int16_t>(std::clamp(value, -1.f, 1.f) * 32767.f);
    }
}

void MixerThread()
{
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);

    WAVEFORMATEX format = {};
    format.wFormatTag = WAVE_FORMAT_PCM;
    format.nChannels = kChannels;
    format.nSamplesPerSec = kSampleRate;
    format.wBitsPerSample = 16;
    format.nBlockAlign = static_cast<WORD>(kChannels * sizeof(int16_t));
    format.nAvgBytesPerSec = kSampleRate * format.nBlockAlign;

    while (true)
    {
        // Idle: muted, window hidden, or shutting down. No wave device is open
        // and this thread sleeps until the menu is shown again or the app exits.
        if (!g_running.load(std::memory_order_relaxed) || g_muted.load(std::memory_order_acquire))
        {
            if (!g_running.load(std::memory_order_relaxed))
                break;
            ::WaitForSingleObject(g_wakeEvent, INFINITE);
            continue;
        }

        g_bufferEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        MMRESULT result = waveOutOpen(&g_waveOut, WAVE_MAPPER, &format, reinterpret_cast<DWORD_PTR>(g_bufferEvent), 0, CALLBACK_EVENT);
        if (result != MMSYSERR_NOERROR || !g_waveOut || !g_bufferEvent)
        {
            if (g_bufferEvent) { CloseHandle(g_bufferEvent); g_bufferEvent = nullptr; }
            ::WaitForSingleObject(g_wakeEvent, 500);
            continue;
        }

        for (int i = 0; i < kBufferCount; ++i)
        {
            std::memset(g_buffers[i], 0, sizeof(g_buffers[i]));
            g_headers[i] = {};
            g_headers[i].lpData = reinterpret_cast<LPSTR>(g_buffers[i]);
            g_headers[i].dwBufferLength = static_cast<DWORD>(sizeof(g_buffers[i]));
            waveOutPrepareHeader(g_waveOut, &g_headers[i], sizeof(WAVEHDR));
            FillBuffer(g_buffers[i]);
            waveOutWrite(g_waveOut, &g_headers[i], sizeof(WAVEHDR));
        }
        g_deviceOpen.store(true, std::memory_order_release);
        g_deviceReady.store(true, std::memory_order_release);

        while (g_running.load(std::memory_order_relaxed) && !g_muted.load(std::memory_order_acquire))
        {
            WaitForSingleObject(g_bufferEvent, 40);
            if (!g_running.load(std::memory_order_relaxed) || g_muted.load(std::memory_order_acquire))
                break;
            for (int i = 0; i < kBufferCount; ++i)
            {
                if ((g_headers[i].dwFlags & WHDR_DONE) == 0)
                    continue;
                waveOutUnprepareHeader(g_waveOut, &g_headers[i], sizeof(WAVEHDR));
                FillBuffer(g_buffers[i]);
                waveOutPrepareHeader(g_waveOut, &g_headers[i], sizeof(WAVEHDR));
                waveOutWrite(g_waveOut, &g_headers[i], sizeof(WAVEHDR));
            }
        }

        g_deviceReady.store(false, std::memory_order_release);
        g_deviceOpen.store(false, std::memory_order_release);
        waveOutReset(g_waveOut);
        for (int i = 0; i < kBufferCount; ++i)
            waveOutUnprepareHeader(g_waveOut, &g_headers[i], sizeof(WAVEHDR));
        waveOutClose(g_waveOut);
        g_waveOut = nullptr;
        CloseHandle(g_bufferEvent);
        g_bufferEvent = nullptr;
    }
    CoUninitialize();
}

bool LoadWav(const std::filesystem::path& path, std::vector<int16_t>& output)
{
    std::ifstream file(path, std::ios::binary);
    if (!file)
        return false;
    std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    return LoadWavBytes(bytes, output);
}

bool AddDecodedSound(const std::string& display, std::vector<int16_t>&& samples)
{
    for (const Sound& existing : g_sounds)
        if (_stricmp(existing.display.c_str(), display.c_str()) == 0)
            return false;
    Sound sound;
    sound.display = display;
    sound.samples = std::move(samples);
    g_sounds.push_back(std::move(sound));
    return true;
}

void AddSoundFile(const std::filesystem::path& path)
{
    std::vector<int16_t> samples;
    if (!LoadWav(path, samples))
        return;
    AddDecodedSound(PrettifySoundName(path.stem().string()), std::move(samples));
}

// Embedded sound resources (named RCDATA entries, see aurora.rc). They are
// decoded from the exe itself first, so the single exe always has the full UI
// sound set with no files beside it.
void AddEmbeddedSound(const wchar_t* resourceName, const char* displayName)
{
    for (const Sound& existing : g_sounds)
        if (_stricmp(existing.display.c_str(), displayName) == 0)
            return;
    HRSRC resource = resourceName ? ::FindResourceW(nullptr, resourceName, RT_RCDATA) : nullptr;
    if (!resource)
        return;
    const DWORD size = ::SizeofResource(nullptr, resource);
    HGLOBAL handle = ::LoadResource(nullptr, resource);
    const void* data = handle ? ::LockResource(handle) : nullptr;
    if (!data || size == 0)
        return;
    std::vector<uint8_t> bytes(static_cast<const uint8_t*>(data), static_cast<const uint8_t*>(data) + size);
    std::vector<int16_t> samples;
    if (!LoadWavBytes(bytes, samples))
        return;
    AddDecodedSound(displayName, std::move(samples));
}

Voice* AllocateVoice()
{
    for (Voice& voice : g_voices)
        if (!voice.active)
            return &voice;
    // Prefer stealing a fading hover cue, then the oldest voice.
    Voice* best = nullptr;
    for (Voice& voice : g_voices)
    {
        if (!voice.active)
            continue;
        if (voice.hover && !voice.stopping)
            return &voice;
        if (!best || voice.serial < best->serial)
            best = &voice;
    }
    return best ? best : &g_voices[0];
}
} // namespace

bool AuroraAudioInit()
{
    if (g_running.load())
        return g_deviceReady.load();

    // 1) Embedded resource pack first. Every UI cue lives inside the exe as a
    //    named RCDATA resource, so the single exe works alone in any folder.
    for (const EmbeddedSoundResource& item : kEmbeddedSounds)
        AddEmbeddedSound(item.resource, item.name);

    // 2) Optional extra cues next to the exe. They only add names that are not
    //    already embedded, so a stray folder never breaks the standalone set.
    const std::filesystem::path folder = AuroraExecutableFolder() / L"sounds";
    std::error_code error;
    if (std::filesystem::is_directory(folder, error))
    {
        // Legacy one-shot cues that sit directly in sounds/.
        for (const auto& entry : std::filesystem::directory_iterator(folder, error))
        {
            if (error) { error.clear(); continue; }
            if (!entry.is_regular_file(error))
            {
                error.clear();
                continue;
            }
            const std::wstring ext = entry.path().extension().wstring();
            if (_wcsicmp(ext.c_str(), L".wav") == 0)
                AddSoundFile(entry.path());
        }

        // JDSherbert pack: Mono/wav (SD) has every sound once, with small
        //    files. The HD, Stereo, ogg, mp3 and m4a copies are the same cues
        //    and are deliberately skipped: loading them too only duplicated
        //    every entry in the picker and tripled memory and startup time.
        const std::filesystem::path pack = folder / L"JDSherbert - Ultimate UI SFX Pack (FREE)"
            / L"JDSherbert - Ultimate UI SFX Pack (FREE)" / L"Mono" / L"wav (SD)";
        if (std::filesystem::is_directory(pack, error))
        {
            for (const auto& entry : std::filesystem::directory_iterator(pack, error))
            {
                if (error) { error.clear(); continue; }
                if (!entry.is_regular_file(error))
                {
                    error.clear();
                    continue;
                }
                const std::wstring ext = entry.path().extension().wstring();
                if (_wcsicmp(ext.c_str(), L".wav") == 0)
                    AddSoundFile(entry.path());
            }
        }
    }

    std::sort(g_sounds.begin(), g_sounds.end(), [](const Sound& a, const Sound& b)
    {
        return _stricmp(a.display.c_str(), b.display.c_str()) < 0;
    });
    g_names.clear();
    g_names.reserve(g_sounds.size());
    for (const Sound& sound : g_sounds)
        g_names.push_back(sound.display);

    g_muted.store(true, std::memory_order_relaxed);
    if (!g_wakeEvent)
        g_wakeEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    g_running.store(true);
    g_thread = std::thread(MixerThread);
    return true;
}

void AuroraAudioShutdown()
{
    if (!g_running.exchange(false))
        return;
    if (g_wakeEvent)
        ::SetEvent(g_wakeEvent);
    if (g_thread.joinable())
        g_thread.join();
    if (g_wakeEvent)
    {
        ::CloseHandle(g_wakeEvent);
        g_wakeEvent = nullptr;
    }
    g_deviceOpen.store(false, std::memory_order_release);
    g_deviceReady.store(false, std::memory_order_release);
    std::lock_guard<std::mutex> lock(g_mutex);
    for (Voice& voice : g_voices)
        voice.active = false;
    g_sounds.clear();
    g_names.clear();
}

const std::vector<std::string>& AuroraSoundNames()
{
    return g_names;
}

int AuroraAudioEmbeddedResourceCount()
{
    return kEmbeddedSoundCount;
}

const char* AuroraAudioEmbeddedResourceName(int index)
{
    if (index < 0 || index >= kEmbeddedSoundCount)
        return "";
    static std::string names[kEmbeddedSoundCount];
    static bool ready = false;
    if (!ready)
    {
        for (int i = 0; i < kEmbeddedSoundCount; ++i)
        {
            const wchar_t* resource = kEmbeddedSounds[i].resource;
            for (; resource && *resource; ++resource)
                if (*resource > 0 && *resource < 128)
                    names[i].push_back(static_cast<char>(*resource));
        }
        ready = true;
    }
    return names[index].c_str();
}

int AuroraAudioSoundIndex(const char* displayName)
{
    if (!displayName)
        return -1;
    for (int i = 0; i < static_cast<int>(g_names.size()); ++i)
        if (_stricmp(g_names[i].c_str(), displayName) == 0)
            return i;
    return -1;
}

const char* AuroraAudioLastCueName()
{
    const int index = g_lastCueSound.load(std::memory_order_relaxed);
    if (index < 0 || index >= static_cast<int>(g_names.size()))
        return "";
    return g_names[index].c_str();
}

unsigned long long AuroraAudioCueSerial()
{
    return g_cueSerial.load(std::memory_order_acquire);
}

bool AuroraAudioLastCueHover()
{
    return g_lastCueHover.load(std::memory_order_relaxed);
}

void AuroraAudioPlayPitched(int index, float gain, float pitchRatio, bool hover, bool announce)
{
    if (index < 0 || index >= static_cast<int>(g_sounds.size()))
        return;
    if (announce)
    {
        // Record the requested embedded cue so the UI can show which sound was
        // just played, even when the audio device is busy or absent.
        g_lastCueSound.store(index, std::memory_order_relaxed);
        g_lastCueHover.store(hover, std::memory_order_relaxed);
        g_cueSerial.fetch_add(1, std::memory_order_release);
    }
    if (!g_deviceReady.load() || g_muted.load())
        return;
    if (pitchRatio < 0.25f) pitchRatio = 0.25f;
    if (pitchRatio > 4.f) pitchRatio = 4.f;
    std::lock_guard<std::mutex> lock(g_mutex);
    if (hover)
    {
        // Only one hover cue lives at a time; the previous one fades out over
        // a few milliseconds instead of being chopped.
        for (Voice& voice : g_voices)
        {
            if (voice.active && voice.hover && !voice.stopping)
            {
                voice.stopping = true;
                voice.stopFade = kStopFadeSamples / 2;
            }
        }
    }
    Voice* slot = AllocateVoice();
    if (!slot)
        return;
    const unsigned long long serial = ++g_serial;
    *slot = Voice{};
    slot->active = true;
    slot->hover = hover;
    slot->sound = index;
    slot->rate = pitchRatio;
    slot->gain = std::clamp(gain, 0.f, 1.f);
    slot->serial = serial;
}

void AuroraAudioPlay(int index, float gain, bool hover, bool announce)
{
    AuroraAudioPlayPitched(index, gain, 1.f, hover, announce);
}

void AuroraAudioPlayTone(float frequencyHz, int milliseconds, float gain)
{
    if (!g_deviceReady.load() || g_muted.load())
        return;
    if (frequencyHz < 40.f) frequencyHz = 40.f;
    if (frequencyHz > 12000.f) frequencyHz = 12000.f;
    const int samples = std::max(1, milliseconds) * kSampleRate / 1000;
    std::lock_guard<std::mutex> lock(g_mutex);
    Voice* slot = AllocateVoice();
    if (!slot)
        return;
    const unsigned long long serial = ++g_serial;
    *slot = Voice{};
    slot->active = true;
    slot->tone = true;
    slot->gain = std::clamp(gain, 0.f, 1.f);
    slot->serial = serial;
    slot->phase = 0.0;
    slot->phaseStep = 2.0 * 3.14159265358979323846 * static_cast<double>(frequencyHz) / static_cast<double>(kSampleRate);
    slot->samplesLeft = samples;
    slot->samplesTotal = samples;
}

void AuroraAudioPlayBeep(bool on)
{
    // Classic two-tone beep: higher for On, lower for Off.
    AuroraAudioPlayTone(on ? 1175.f : 660.f, 60, 0.9f);
}

void AuroraAudioSetVolume(float volume01)
{
    g_volume.store(std::clamp(volume01, 0.f, 1.f), std::memory_order_relaxed);
}

float AuroraAudioGetVolume()
{
    return g_volume.load(std::memory_order_relaxed);
}

void AuroraAudioSetMuted(bool muted)
{
    const bool wasMuted = g_muted.exchange(muted, std::memory_order_acq_rel);
    if (wasMuted == muted)
        return;
    // A real change wakes the mixer: it opens the device when the menu is
    // shown and closes it when the menu hides.
    if (g_wakeEvent)
        ::SetEvent(g_wakeEvent);
    if (!muted)
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        for (Voice& voice : g_voices)
            voice.active = false;
    }
}

bool AuroraAudioMuted()
{
    return g_muted.load(std::memory_order_relaxed);
}

bool AuroraAudioDeviceReady()
{
    return g_deviceReady.load();
}

AuroraFeatureSoundSettings AuroraAudioGetFeatureSound(int feature)
{
    if (feature < 0 || feature >= AuroraSoundFeatureCount)
        return AuroraFeatureSoundSettings{};
    return g_featureSounds[feature];
}

void AuroraAudioSetFeatureSound(int feature, const AuroraFeatureSoundSettings& settings)
{
    if (feature < 0 || feature >= AuroraSoundFeatureCount)
        return;
    AuroraFeatureSoundSettings clean = settings;
    clean.pitchSemitones = std::clamp(clean.pitchSemitones, 0, 12);
    const int maxSound = kEmbeddedSoundCount - 1;
    clean.soundIndex = (clean.soundIndex < 0) ? -1 : std::min(clean.soundIndex, maxSound);
    clean.onSoundIndex = (clean.onSoundIndex < 0) ? -1 : std::min(clean.onSoundIndex, maxSound);
    clean.offSoundIndex = (clean.offSoundIndex < 0) ? -1 : std::min(clean.offSoundIndex, maxSound);
    g_featureSounds[feature] = clean;
}

void AuroraAudioFeatureState(int feature, bool on)
{
    if (feature < 0 || feature >= AuroraSoundFeatureCount)
        return;
    const AuroraFeatureSoundSettings& settings = g_featureSounds[feature];
    if (on ? !settings.onEnabled : !settings.offEnabled)
        return;
    if (settings.useBeep)
    {
        AuroraAudioPlayBeep(on);
        return;
    }
    // Round 21: a separate sound can be picked for On and for Off. Each action
    // uses a fixed pitch, and On always plays higher than Off.
    int index = on ? settings.onSoundIndex : settings.offSoundIndex;
    if (index < 0 && settings.onSoundIndex < 0 && settings.offSoundIndex < 0)
        index = settings.soundIndex; // old configs kept one shared cue
    if (index < 0 || index >= static_cast<int>(g_names.size()))
    {
        // Default cue: "Select 1" when present, else the first sound.
        index = 0;
        for (int i = 0; i < static_cast<int>(g_names.size()); ++i)
            if (_stricmp(g_names[i].c_str(), "Select 1") == 0)
            {
                index = i;
                break;
            }
    }
    const float ratio = std::pow(2.f, static_cast<float>(on ? kAuroraOnSemitones : kAuroraOffSemitones) / 12.f);
    AuroraAudioPlayPitched(index, 0.8f, ratio, false);
}

namespace
{
    std::atomic<bool> g_cuesSuppressed{ false };
}

void AuroraAudioSetCuesSuppressed(bool suppressed)
{
    g_cuesSuppressed.store(suppressed, std::memory_order_relaxed);
}

void AuroraAudioCue(int feature, bool on)
{
    if (!g_cuesSuppressed.load(std::memory_order_relaxed))
        AuroraAudioFeatureState(feature, on);
}

AuroraAudioAudit AuroraAudioAuditSamples()
{
    AuroraAudioAudit audit;
    int64_t sum = 0;
    int64_t count = 0;
    int peak = 0;
    for (const Sound& sound : g_sounds)
    {
        if (sound.samples.empty())
            continue;
        ++audit.samples;
        for (int16_t raw : sound.samples)
        {
            const int a = raw < 0 ? -static_cast<int>(raw) : static_cast<int>(raw);
            sum += raw;
            ++count;
            if (a > peak)
                peak = a;
            if (a >= 32767)
                ++audit.clipped;
        }
    }
    if (count > 0)
    {
        audit.peak = static_cast<float>(peak) / 32768.f;
        audit.dc = std::fabs(static_cast<float>(sum) / static_cast<float>(count)) / 32768.f;
    }
    return audit;
}

bool AuroraAudioOutputIdle()
{
    return !g_deviceOpen.load(std::memory_order_acquire) && g_muted.load(std::memory_order_acquire);
}

bool AuroraAudioMixerSilentWhenMuted()
{
    const bool wasMuted = g_muted.exchange(true, std::memory_order_acq_rel);
    int16_t buffer[kBlockFrames * kChannels] = {};
    FillBuffer(buffer);
    bool silent = true;
    for (int16_t v : buffer)
    {
        if (v != 0)
        {
            silent = false;
            break;
        }
    }
    g_muted.store(wasMuted, std::memory_order_release);
    return silent;
}
