#pragma once
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <queue>
#include <string>
#include <thread>
#include <vector>

class VoiceSystem {
public:
    VoiceSystem();
    ~VoiceSystem();

    VoiceSystem(const VoiceSystem&) = delete;
    VoiceSystem& operator=(const VoiceSystem&) = delete;

    void start();
    void stop();

    void speakAsync(const std::string& text, const std::string& voiceStyle = "calm");
    bool isSpeaking() const { return speaking_.load(); }

private:
    struct SpeechJob {
        std::string text;
        std::string voiceStyle;
    };

    void workerLoop();
    bool synthesizeGemini(const std::string& model, const std::string& text,
        std::vector<uint8_t>& outPcm, uint32_t& outSampleRate,
        uint16_t& outChannels, uint16_t& outBitsPerSample);
    bool synthesizeOpenAI(const std::string& text,
        std::vector<uint8_t>& outPcm, uint32_t& outSampleRate,
        uint16_t& outChannels, uint16_t& outBitsPerSample);
    void playPcmBlocking(std::vector<uint8_t>& pcmBytes, uint32_t sampleRate,
        uint16_t channels, uint16_t bitsPerSample);

    std::string geminiKey_;
    std::string openaiKey_;
    std::string voiceName_ = "Charon";

    std::mutex queueMtx_;
    std::condition_variable cv_;
    std::queue<SpeechJob> queue_;

    std::atomic<bool> running_{ false };
    std::atomic<bool> speaking_{ false };
    std::atomic<bool> cancelPlayback_{ false };
    std::thread worker_;
};