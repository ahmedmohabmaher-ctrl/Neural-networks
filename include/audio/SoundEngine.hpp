#pragma once
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmsystem.h>
#endif

enum class SfxType {
    UiClick,
    LightHit,
    HeavyHit,
    KickHit,
    Block,
    PerfectBlock,
    Dodge,
    Overdrive,
    KO,
    Victory,
    CrowdCheer,
    CrowdGasp
};

class SoundEngine {
public:
    SoundEngine() = default;
    ~SoundEngine() { stop(); }

    SoundEngine(const SoundEngine&) = delete;
    SoundEngine& operator=(const SoundEngine&) = delete;

    // Loads real .wav recordings from assets/audio/ if present
    void loadDirectory(const std::string& dir) {
        std::lock_guard<std::mutex> lock(mtx_);
        clips_.clear();
        ambienceClips_.clear();

        auto tryLoadSfx = [&](SfxType type, const std::string& file) {
            WavClip clip;
            std::string path = dir + "/" + file;
            if (loadWavFile(path, clip)) {
                clips_[static_cast<int>(type)] = std::move(clip);
                std::cout << "[Audio] Loaded SFX: " << path << "\n";
            }
            };

        auto tryLoadAmb = [&](int styleId, const std::string& file) {
            WavClip clip;
            std::string path = dir + "/" + file;
            if (loadWavFile(path, clip)) {
                ambienceClips_[styleId] = std::move(clip);
                std::cout << "[Audio] Loaded Ambience: " << path << "\n";
            }
            };

        // Combat & UI one-shot SFX
        tryLoadSfx(SfxType::UiClick, "ui_click.wav");
        tryLoadSfx(SfxType::LightHit, "punch_light.wav");
        tryLoadSfx(SfxType::HeavyHit, "punch_heavy.wav");
        tryLoadSfx(SfxType::KickHit, "kick.wav");
        tryLoadSfx(SfxType::Block, "block.wav");
        tryLoadSfx(SfxType::PerfectBlock, "perfect_block.wav");
        tryLoadSfx(SfxType::Dodge, "dodge.wav");
        tryLoadSfx(SfxType::Overdrive, "overdrive.wav");
        tryLoadSfx(SfxType::KO, "ko.wav");
        tryLoadSfx(SfxType::Victory, "victory.wav");
        tryLoadSfx(SfxType::CrowdCheer, "crowd_cheer.wav");
        tryLoadSfx(SfxType::CrowdGasp, "crowd_gasp.wav");

        // Looping crowd / arena beds (-1 = universal fallback crowd_loop.wav)
        tryLoadAmb(-1, "crowd_loop.wav");
        tryLoadAmb(0, "ambience_mma.wav");
        tryLoadAmb(1, "ambience_jungle.wav");
        tryLoadAmb(2, "ambience_streets.wav");
        tryLoadAmb(3, "ambience_field.wav");

        if (clips_.empty() && ambienceClips_.empty()) {
            std::cout << "[Audio] No .wav files found in " << dir
                << " — using built-in minimal fallback audio.\n";
        }
    }

    void start() {
        if (running_.exchange(true)) return;
#ifdef _WIN32
        worker_ = std::thread(&SoundEngine::audioLoop, this);
#endif
    }

    void stop() {
        if (!running_.exchange(false)) return;
        if (worker_.joinable()) worker_.join();
    }

    void setEnabled(bool enabled) { enabled_.store(enabled); }
    void setArenaStyle(int styleId) { arenaStyle_.store(styleId); }
    void setCrowdExcitement(float excitement) {
        crowdExcitement_.store(std::clamp(excitement, 0.0f, 1.0f));
    }

    // Crowd ambience & cheers ONLY play when inMatch == true
    void setInMatch(bool inMatch) {
        bool wasInMatch = inMatch_.exchange(inMatch);
        if (wasInMatch && !inMatch) {
            // Immediately stop active crowd cheers when leaving the arena
            std::lock_guard<std::mutex> lock(mtx_);
            voices_.erase(
                std::remove_if(voices_.begin(), voices_.end(), [](const ActiveVoice& v) {
                    return v.type == SfxType::CrowdCheer || v.type == SfxType::CrowdGasp;
                    }),
                voices_.end());
        }
    }

    void play(SfxType type, float volume = 1.0f) {
        if (!enabled_.load()) return;

        // Block crowd cheers/gasps outside an active fight
        if (!inMatch_.load() && (type == SfxType::CrowdCheer || type == SfxType::CrowdGasp)) {
            return;
        }

        std::lock_guard<std::mutex> lock(mtx_);
        if (voices_.size() >= 24) return;

        ActiveVoice v;
        v.type = type;
        v.volume = std::clamp(volume, 0.0f, 1.5f);
        v.seed = ++voiceCounter_ * 7919u + 1337u;

        // Slight random pitch shift (+/- 7%) on combat impacts so hits feel organic
        float randUnit = fastNoise(v.seed); // -1..1
        bool varyPitch = (type == SfxType::LightHit || type == SfxType::HeavyHit ||
            type == SfxType::KickHit || type == SfxType::Block ||
            type == SfxType::Dodge);
        float pitchScale = varyPitch ? (1.0f + randUnit * 0.07f) : 1.0f;

        auto it = clips_.find(static_cast<int>(type));
        if (it != clips_.end() && !it->second.samples.empty()) {
            v.clip = &it->second;
            v.samplePos = 0.0;
            v.sampleStep = (static_cast<double>(v.clip->sampleRate) / static_cast<double>(SAMPLE_RATE)) * pitchScale;
            v.duration = static_cast<float>(v.clip->samples.size()) / static_cast<float>(v.clip->sampleRate);
        }
        else {
            v.clip = nullptr;
            v.duration = fallbackDuration(type);
        }

        voices_.push_back(v);
    }

private:
    static constexpr int SAMPLE_RATE = 44100;
    static constexpr int BUFFER_SAMPLES = 1024;
    static constexpr int NUM_BUFFERS = 4;
    static constexpr float AUDIO_PI = 3.14159265359f;

    struct WavClip {
        uint32_t sampleRate = 44100;
        std::vector<float> samples; // Normalized mono float (-1.0 .. 1.0)
    };

    struct ActiveVoice {
        SfxType type = SfxType::UiClick;
        const WavClip* clip = nullptr;
        double samplePos = 0.0;
        double sampleStep = 1.0;
        float volume = 1.0f;
        float time = 0.0f;
        float duration = 0.2f;
        float phase = 0.0f;
        float lp1 = 0.0f;
        float lp2 = 0.0f;
        uint32_t seed = 1;
        bool finished = false;
    };

    static inline float fastNoise(uint32_t& state) {
        state = state * 1664525u + 1013904223u;
        return static_cast<float>(static_cast<int32_t>(state)) / 2147483648.0f;
    }

    static float fallbackDuration(SfxType type) {
        switch (type) {
        case SfxType::UiClick:      return 0.045f;
        case SfxType::LightHit:     return 0.12f;
        case SfxType::HeavyHit:     return 0.24f;
        case SfxType::KickHit:      return 0.18f;
        case SfxType::Block:        return 0.14f;
        case SfxType::PerfectBlock: return 0.30f;
        case SfxType::Dodge:        return 0.15f;
        case SfxType::Overdrive:    return 0.55f;
        case SfxType::KO:           return 0.90f;
        case SfxType::Victory:      return 0.85f;
        case SfxType::CrowdCheer:   return 1.20f;
        case SfxType::CrowdGasp:    return 0.65f;
        }
        return 0.2f;
    }

    // Standard RIFF/WAV loader (PCM 8/16/24/32-bit + 32-bit IEEE float, mono or stereo)
    static bool loadWavFile(const std::string& path, WavClip& out) {
        if (!std::filesystem::exists(path)) return false;
        std::ifstream f(path, std::ios::binary);
        if (!f.is_open()) return false;

        char riff[4];
        uint32_t fileSize = 0;
        char wave[4];
        f.read(riff, 4);
        f.read(reinterpret_cast<char*>(&fileSize), 4);
        f.read(wave, 4);
        if (!f || std::memcmp(riff, "RIFF", 4) != 0 || std::memcmp(wave, "WAVE", 4) != 0) {
            return false;
        }

        uint16_t audioFormat = 0;
        uint16_t numChannels = 0;
        uint32_t sampleRate = 0;
        uint16_t bitsPerSample = 0;
        std::vector<uint8_t> rawData;

        while (f) {
            char chunkId[4];
            uint32_t chunkSize = 0;
            f.read(chunkId, 4);
            f.read(reinterpret_cast<char*>(&chunkSize), 4);
            if (!f) break;

            if (std::memcmp(chunkId, "fmt ", 4) == 0) {
                std::vector<uint8_t> fmtBuf(chunkSize);
                f.read(reinterpret_cast<char*>(fmtBuf.data()), chunkSize);
                if (chunkSize >= 16) {
                    std::memcpy(&audioFormat, fmtBuf.data() + 0, 2);
                    std::memcpy(&numChannels, fmtBuf.data() + 2, 2);
                    std::memcpy(&sampleRate, fmtBuf.data() + 4, 4);
                    std::memcpy(&bitsPerSample, fmtBuf.data() + 14, 2);
                    // Handle WAVE_FORMAT_EXTENSIBLE (0xFFFE)
                    if (audioFormat == 0xFFFE && chunkSize >= 26) {
                        uint16_t subFormat = 0;
                        std::memcpy(&subFormat, fmtBuf.data() + 24, 2);
                        audioFormat = subFormat;
                    }
                }
            }
            else if (std::memcmp(chunkId, "data", 4) == 0) {
                rawData.resize(chunkSize);
                f.read(reinterpret_cast<char*>(rawData.data()), chunkSize);
            }
            else {
                f.seekg(chunkSize, std::ios::cur);
            }

            // WAV chunks are word-aligned (pad byte if odd length)
            if (chunkSize & 1) f.seekg(1, std::ios::cur);
        }

        if (rawData.empty() || numChannels == 0 || sampleRate == 0 || bitsPerSample == 0) return false;
        if (audioFormat != 1 && audioFormat != 3) return false;

        size_t bytesPerSample = bitsPerSample / 8;
        size_t frameBytes = bytesPerSample * numChannels;
        if (frameBytes == 0) return false;
        size_t numFrames = rawData.size() / frameBytes;

        out.sampleRate = sampleRate;
        out.samples.resize(numFrames);

        const uint8_t* ptr = rawData.data();
        for (size_t i = 0; i < numFrames; ++i) {
            float sum = 0.0f;
            for (uint16_t ch = 0; ch < numChannels; ++ch) {
                const uint8_t* s = ptr + (i * numChannels + ch) * bytesPerSample;
                float val = 0.0f;
                if (audioFormat == 3 && bitsPerSample == 32) {
                    std::memcpy(&val, s, 4);
                }
                else if (bitsPerSample == 16) {
                    int16_t v16 = 0;
                    std::memcpy(&v16, s, 2);
                    val = static_cast<float>(v16) / 32768.0f;
                }
                else if (bitsPerSample == 8) {
                    val = (static_cast<float>(s[0]) - 128.0f) / 128.0f;
                }
                else if (bitsPerSample == 24) {
                    int32_t v24 = (static_cast<int32_t>(s[0])) |
                        (static_cast<int32_t>(s[1]) << 8) |
                        (static_cast<int32_t>(static_cast<int8_t>(s[2])) << 16);
                    val = static_cast<float>(v24) / 8388608.0f;
                }
                else if (bitsPerSample == 32) {
                    int32_t v32 = 0;
                    std::memcpy(&v32, s, 4);
                    val = static_cast<float>(v32) / 2147483648.0f;
                }
                sum += val;
            }
            out.samples[i] = sum / static_cast<float>(numChannels);
        }
        return !out.samples.empty();
    }

    // Cleaner, deeper, non-harsh fallback synth (only used when a .wav file is missing)
    float renderFallbackSample(ActiveVoice& v, float dt) {
        float t = v.time;
        float env = std::max(0.0f, 1.0f - (t / v.duration));
        float n = fastNoise(v.seed);
        float out = 0.0f;

        switch (v.type) {
        case SfxType::UiClick: {
            v.phase += 2.0f * AUDIO_PI * (520.0f + 180.0f * env) * dt;
            out = std::sin(v.phase) * env * env * env * 0.22f;
            break;
        }
        case SfxType::LightHit: {
            // Tight damped leather glove thud
            float freq = 52.0f + 130.0f * std::exp(-t * 42.0f);
            v.phase += 2.0f * AUDIO_PI * freq * dt;
            v.lp1 += 0.14f * (n - v.lp1);
            out = (std::sin(v.phase) * std::exp(-t * 32.0f) * 0.75f + v.lp1 * std::exp(-t * 65.0f) * 0.55f) * 0.65f;
            break;
        }
        case SfxType::HeavyHit: {
            // Deep cinematic bass impact
            float freq = 36.0f + 115.0f * std::exp(-t * 24.0f);
            v.phase += 2.0f * AUDIO_PI * freq * dt;
            v.lp1 += 0.10f * (n - v.lp1);
            out = (std::tanh(std::sin(v.phase) * 1.9f) * std::exp(-t * 14.0f) * 0.85f + v.lp1 * std::exp(-t * 30.0f) * 0.55f) * 0.78f;
            break;
        }
        case SfxType::KickHit: {
            float freq = 45.0f + 160.0f * std::exp(-t * 28.0f);
            v.phase += 2.0f * AUDIO_PI * freq * dt;
            v.lp1 += 0.16f * (n - v.lp1);
            out = (std::sin(v.phase) * std::exp(-t * 22.0f) * 0.80f + v.lp1 * std::exp(-t * 40.0f) * 0.45f) * 0.72f;
            break;
        }
        case SfxType::Block: {
            float freq = 95.0f + 60.0f * std::exp(-t * 35.0f);
            v.phase += 2.0f * AUDIO_PI * freq * dt;
            v.lp1 += 0.12f * (n - v.lp1);
            out = (std::sin(v.phase) * std::exp(-t * 26.0f) * 0.65f + v.lp1 * std::exp(-t * 50.0f) * 0.40f) * 0.55f;
            break;
        }
        case SfxType::PerfectBlock: {
            float chime = std::sin(2.0f * AUDIO_PI * 660.0f * t) * 0.45f
                + std::sin(2.0f * AUDIO_PI * 990.0f * t) * 0.25f;
            out = chime * std::exp(-t * 11.0f) * 0.45f;
            break;
        }
        case SfxType::Dodge: {
            v.lp1 += 0.08f * (n - v.lp1);
            out = v.lp1 * std::sin(env * AUDIO_PI) * 0.35f;
            break;
        }
        case SfxType::Overdrive: {
            float freq = 58.0f + 160.0f * std::exp(-t * 7.0f);
            v.phase += 2.0f * AUDIO_PI * freq * dt;
            v.lp1 += 0.08f * (n - v.lp1);
            out = (std::tanh(std::sin(v.phase) * 2.0f) * 0.65f + v.lp1 * 0.35f) * env * 0.72f;
            break;
        }
        case SfxType::KO: {
            float sub = std::sin(2.0f * AUDIO_PI * 52.0f * t) * 0.75f
                + std::sin(2.0f * AUDIO_PI * 104.0f * t) * 0.30f;
            out = sub * std::exp(-t * 3.2f) * 0.78f;
            break;
        }
        case SfxType::Victory: {
            float f = (t < 0.22f) ? 440.0f : (t < 0.44f ? 554.37f : 659.25f);
            out = std::sin(2.0f * AUDIO_PI * f * t) * env * 0.32f;
            break;
        }
        case SfxType::CrowdCheer:
        case SfxType::CrowdGasp: {
            // Soft warm muffled swell (no harsh sine tone or static hiss)
            float atk = std::min(1.0f, t / 0.22f);
            v.lp1 += 0.06f * (n - v.lp1);
            v.lp2 += 0.018f * (v.lp1 - v.lp2);
            float warmRoar = (v.lp1 - v.lp2 * 0.65f);
            out = warmRoar * atk * std::pow(env, 0.8f) * 0.42f;
            break;
        }
        }

        v.time += dt;
        if (v.time >= v.duration) v.finished = true;
        return out * v.volume;
    }

    float sampleClipLinear(const WavClip& clip, double pos) {
        size_t idx = static_cast<size_t>(pos);
        if (idx >= clip.samples.size()) return 0.0f;
        size_t next = std::min(idx + 1, clip.samples.size() - 1);
        float frac = static_cast<float>(pos - static_cast<double>(idx));
        return clip.samples[idx] + (clip.samples[next] - clip.samples[idx]) * frac;
    }

    void fillBuffer(int16_t* dst, int count) {
        const float dt = 1.0f / static_cast<float>(SAMPLE_RATE);
        bool on = enabled_.load();
        bool inMatch = inMatch_.load();
        int style = arenaStyle_.load();
        float excite = crowdExcitement_.load();

        std::lock_guard<std::mutex> lock(mtx_);

        // Pick arena-specific WAV loop if loaded, else universal crowd_loop.wav
        const WavClip* activeAmb = nullptr;
        auto itStyle = ambienceClips_.find(style);
        if (itStyle != ambienceClips_.end()) activeAmb = &itStyle->second;
        else {
            auto itDef = ambienceClips_.find(-1);
            if (itDef != ambienceClips_.end()) activeAmb = &itDef->second;
        }

        for (int i = 0; i < count; ++i) {
            if (!on) {
                dst[i] = 0;
                continue;
            }

            // Smoothly fade crowd ambience in ONLY during active fights (0 on Start / Select screens)
            float targetAmbGain = inMatch ? (0.32f + excite * 0.58f) : 0.0f;
            ambGain_ += (targetAmbGain - ambGain_) * (dt * 4.5f);

            float mix = 0.0f;

            if (ambGain_ > 0.001f) {
                if (activeAmb && !activeAmb->samples.empty()) {
                    double step = static_cast<double>(activeAmb->sampleRate) / static_cast<double>(SAMPLE_RATE);
                    ambPos_ += step;
                    if (ambPos_ >= static_cast<double>(activeAmb->samples.size())) {
                        ambPos_ = std::fmod(ambPos_, static_cast<double>(activeAmb->samples.size()));
                    }
                    mix += sampleClipLinear(*activeAmb, ambPos_) * ambGain_ * 0.55f;
                }
                else {
                    // Very subtle, deep stadium murmur fallback when no crowd_loop.wav is installed
                    float n = fastNoise(ambSeed_);
                    ambLp1_ += 0.045f * (n - ambLp1_);
                    ambLp2_ += 0.012f * (ambLp1_ - ambLp2_);
                    mix += (ambLp1_ - ambLp2_ * 0.7f) * ambGain_ * 0.14f;
                }
            }

            // Mix active one-shot SFX voices
            for (auto& v : voices_) {
                if (v.finished) continue;
                if (v.clip) {
                    if (v.samplePos >= static_cast<double>(v.clip->samples.size())) {
                        v.finished = true;
                    }
                    else {
                        mix += sampleClipLinear(*v.clip, v.samplePos) * v.volume;
                        v.samplePos += v.sampleStep;
                    }
                }
                else {
                    mix += renderFallbackSample(v, dt);
                }
            }

            mix = std::tanh(mix * 1.05f);
            dst[i] = static_cast<int16_t>(std::clamp(mix, -1.0f, 1.0f) * 30000.0f);
        }

        voices_.erase(
            std::remove_if(voices_.begin(), voices_.end(), [](const ActiveVoice& v) { return v.finished; }),
            voices_.end());
    }

#ifdef _WIN32
    void audioLoop() {
        WAVEFORMATEX wf{};
        wf.wFormatTag = WAVE_FORMAT_PCM;
        wf.nChannels = 1;
        wf.nSamplesPerSec = SAMPLE_RATE;
        wf.wBitsPerSample = 16;
        wf.nBlockAlign = wf.nChannels * (wf.wBitsPerSample / 8);
        wf.nAvgBytesPerSec = wf.nSamplesPerSec * wf.nBlockAlign;

        HWAVEOUT hWaveOut = nullptr;
        if (waveOutOpen(&hWaveOut, WAVE_MAPPER, &wf, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) {
            return;
        }

        std::vector<std::vector<int16_t>> buffers(NUM_BUFFERS, std::vector<int16_t>(BUFFER_SAMPLES, 0));
        WAVEHDR headers[NUM_BUFFERS]{};

        for (int i = 0; i < NUM_BUFFERS; ++i) {
            headers[i].lpData = reinterpret_cast<LPSTR>(buffers[i].data());
            headers[i].dwBufferLength = BUFFER_SAMPLES * sizeof(int16_t);
            waveOutPrepareHeader(hWaveOut, &headers[i], sizeof(WAVEHDR));
            fillBuffer(buffers[i].data(), BUFFER_SAMPLES);
            waveOutWrite(hWaveOut, &headers[i], sizeof(WAVEHDR));
        }

        while (running_.load()) {
            bool queuedAny = false;
            for (int i = 0; i < NUM_BUFFERS; ++i) {
                if (headers[i].dwFlags & WHDR_DONE) {
                    fillBuffer(buffers[i].data(), BUFFER_SAMPLES);
                    waveOutWrite(hWaveOut, &headers[i], sizeof(WAVEHDR));
                    queuedAny = true;
                }
            }
            if (!queuedAny) {
                std::this_thread::sleep_for(std::chrono::milliseconds(6));
            }
        }

        waveOutReset(hWaveOut);
        for (int i = 0; i < NUM_BUFFERS; ++i) {
            waveOutUnprepareHeader(hWaveOut, &headers[i], sizeof(WAVEHDR));
        }
        waveOutClose(hWaveOut);
    }
#endif

    std::atomic<bool> running_{ false };
    std::atomic<bool> enabled_{ true };
    std::atomic<bool> inMatch_{ false };
    std::atomic<int> arenaStyle_{ 0 };
    std::atomic<float> crowdExcitement_{ 0.25f };
    std::atomic<uint32_t> voiceCounter_{ 1 };

    std::mutex mtx_;
    std::unordered_map<int, WavClip> clips_;
    std::unordered_map<int, WavClip> ambienceClips_;
    std::vector<ActiveVoice> voices_;
    std::thread worker_;

    uint32_t ambSeed_ = 987654321u;
    double ambPos_ = 0.0;
    float ambGain_ = 0.0f;
    float ambLp1_ = 0.0f;
    float ambLp2_ = 0.0f;
};