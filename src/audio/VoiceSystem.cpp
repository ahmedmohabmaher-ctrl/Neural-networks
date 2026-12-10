#include "audio/VoiceSystem.hpp"

#include <curl/curl.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iostream>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmsystem.h>
#endif

namespace {

    size_t curlWriteCallback(void* contents, size_t size, size_t nmemb, void* userp) {
        size_t total = size * nmemb;
        auto* out = static_cast<std::string*>(userp);
        out->append(static_cast<const char*>(contents), total);
        return total;
    }

    std::string trimString(std::string s) {
        auto isTrim = [](unsigned char c) {
            return std::isspace(c) || c == '"' || c == '\'';
            };
        while (!s.empty() && isTrim(static_cast<unsigned char>(s.front()))) s.erase(s.begin());
        while (!s.empty() && isTrim(static_cast<unsigned char>(s.back())))  s.pop_back();
        return s;
    }

    std::string readEnvVar(const char* name) {
        std::string val;
#ifdef _WIN32
        char* buf = nullptr;
        size_t sz = 0;
        if (_dupenv_s(&buf, &sz, name) == 0 && buf != nullptr) {
            val = buf;
            std::free(buf);
        }
#else
        if (const char* env = std::getenv(name)) {
            val = env;
        }
#endif
        return trimString(val);
    }

    std::vector<uint8_t> base64Decode(const std::string& input) {
        static const int8_t T[256] = {
            -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
            -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
            -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,62,-1,-1,-1,63,
            52,53,54,55,56,57,58,59,60,61,-1,-1,-1,-1,-1,-1,
            -1, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9,10,11,12,13,14,
            15,16,17,18,19,20,21,22,23,24,25,-1,-1,-1,-1,-1,
            -1,26,27,28,29,30,31,32,33,34,35,36,37,38,39,40,
            41,42,43,44,45,46,47,48,49,50,51,-1,-1,-1,-1,-1,
            -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
            -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
            -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
            -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
            -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
            -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
            -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
            -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1
        };

        std::vector<uint8_t> out;
        out.reserve((input.size() * 3) / 4);
        int val = 0, valb = -8;
        for (unsigned char c : input) {
            int8_t d = T[c];
            if (d == -1) continue;
            val = (val << 6) + d;
            valb += 6;
            if (valb >= 0) {
                out.push_back(static_cast<uint8_t>((val >> valb) & 0xFF));
                valb -= 8;
            }
        }
        return out;
    }

    // Extracts raw PCM & format from a RIFF/WAV buffer if present; otherwise keeps raw PCM as-is
    bool unwrapWavIfPresent(const std::vector<uint8_t>& raw, const std::string& mimeType,
        std::vector<uint8_t>& outPcm, uint32_t& outSampleRate,
        uint16_t& outChannels, uint16_t& outBitsPerSample) {
        if (raw.empty()) return false;

        if (raw.size() >= 44 && std::memcmp(raw.data(), "RIFF", 4) == 0 &&
            std::memcmp(raw.data() + 8, "WAVE", 4) == 0) {
            size_t pos = 12;
            uint16_t channels = 1;
            uint32_t rate = 24000;
            uint16_t bits = 16;
            const uint8_t* dataPtr = nullptr;
            uint32_t dataSize = 0;

            while (pos + 8 <= raw.size()) {
                char id[4];
                uint32_t chunkSize = 0;
                std::memcpy(id, raw.data() + pos, 4);
                std::memcpy(&chunkSize, raw.data() + pos + 4, 4);
                pos += 8;
                if (pos + chunkSize > raw.size()) {
                    chunkSize = static_cast<uint32_t>(raw.size() - pos);
                }

                if (std::memcmp(id, "fmt ", 4) == 0 && chunkSize >= 16) {
                    std::memcpy(&channels, raw.data() + pos + 2, 2);
                    std::memcpy(&rate, raw.data() + pos + 4, 4);
                    std::memcpy(&bits, raw.data() + pos + 14, 2);
                }
                else if (std::memcmp(id, "data", 4) == 0) {
                    dataPtr = raw.data() + pos;
                    dataSize = chunkSize;
                }
                pos += chunkSize + (chunkSize & 1);
            }

            if (dataPtr && dataSize > 0) {
                outPcm.assign(dataPtr, dataPtr + dataSize);
                outSampleRate = rate;
                outChannels = channels;
                outBitsPerSample = bits;
                return true;
            }
        }

        // Raw headerless PCM (audio/L16;codec=pcm;rate=24000)
        outSampleRate = 24000;
        outChannels = 1;
        outBitsPerSample = 16;

        size_t ratePos = mimeType.find("rate=");
        if (ratePos != std::string::npos) {
            int parsed = std::atoi(mimeType.c_str() + ratePos + 5);
            if (parsed >= 8000 && parsed <= 96000) {
                outSampleRate = static_cast<uint32_t>(parsed);
            }
        }
        outPcm = raw;
        return !outPcm.empty();
    }

    void applySslCertConfig(CURL* curl) {
        if (std::filesystem::exists("cacert.pem")) {
            curl_easy_setopt(curl, CURLOPT_CAINFO, "cacert.pem");
        }
        else {
#ifdef CURLSSLOPT_NATIVE_CA
            curl_easy_setopt(curl, CURLOPT_SSL_OPTIONS, CURLSSLOPT_NATIVE_CA);
#endif
        }
    }

} // namespace

VoiceSystem::VoiceSystem() {
    curl_global_init(CURL_GLOBAL_DEFAULT);
    geminiKey_ = readEnvVar("GEMINI_API_KEY");
    openaiKey_ = readEnvVar("OPENAI_API_KEY");

    if (!geminiKey_.empty()) {
        std::cout << "[Voice] Ready: Gemini 3.8 TTS (Voice: " << voiceName_ << ")\n";
    }
    else if (!openaiKey_.empty()) {
        std::cout << "[Voice] Ready: OpenAI TTS Fallback\n";
    }
    else {
        std::cout << "[Voice] Warning: No GEMINI_API_KEY or OPENAI_API_KEY found — NEXUS TTS disabled.\n";
    }
}

VoiceSystem::~VoiceSystem() {
    stop();
    curl_global_cleanup();
}

void VoiceSystem::start() {
    if (running_.exchange(true)) return;
    worker_ = std::thread(&VoiceSystem::workerLoop, this);
}

void VoiceSystem::stop() {
    if (!running_.exchange(false)) return;
    cancelPlayback_.store(true);
    cv_.notify_all();
    if (worker_.joinable()) {
        worker_.join();
    }
}

void VoiceSystem::speakAsync(const std::string& text, const std::string& voiceStyle) {
    std::string cleaned = trimString(text);
    if (cleaned.empty()) return;
    if (geminiKey_.empty() && openaiKey_.empty()) return;

    // Interrupt older line so NEXUS always reacts immediately during fast fights
    cancelPlayback_.store(true);
    {
        std::lock_guard<std::mutex> lock(queueMtx_);
        while (!queue_.empty()) queue_.pop();
        queue_.push({ std::move(cleaned), voiceStyle });
    }
    cv_.notify_one();
}

void VoiceSystem::workerLoop() {
    while (running_.load()) {
        SpeechJob job;
        {
            std::unique_lock<std::mutex> lock(queueMtx_);
            cv_.wait(lock, [this]() { return !running_.load() || !queue_.empty(); });
            if (!running_.load()) break;
            job = std::move(queue_.front());
            queue_.pop();
            cancelPlayback_.store(false);
        }

        std::vector<uint8_t> pcm;
        uint32_t sampleRate = 24000;
        uint16_t channels = 1;
        uint16_t bitsPerSample = 16;
        bool ok = false;

        if (!geminiKey_.empty()) {
            // Try fast low-latency Flash-Lite TTS first, then full Flash TTS
            ok = synthesizeGemini("gemini-3.8-flash-lite-tts", job.text, pcm, sampleRate, channels, bitsPerSample);
            if (!ok && running_.load() && !cancelPlayback_.load()) {
                ok = synthesizeGemini("gemini-3.8-flash-tts", job.text, pcm, sampleRate, channels, bitsPerSample);
            }
        }
        else if (!openaiKey_.empty()) {
            ok = synthesizeOpenAI(job.text, pcm, sampleRate, channels, bitsPerSample);
        }

        if (ok && running_.load() && !cancelPlayback_.load()) {
            speaking_.store(true);
            playPcmBlocking(pcm, sampleRate, channels, bitsPerSample);
            speaking_.store(false);
        }
    }
}

bool VoiceSystem::synthesizeGemini(const std::string& model, const std::string& text,
    std::vector<uint8_t>& outPcm, uint32_t& outSampleRate,
    uint16_t& outChannels, uint16_t& outBitsPerSample) {
    std::string url = "https://generativelanguage.googleapis.com/v1beta/models/" + model + ":generateContent";

    nlohmann::json payload = {
        {"contents", nlohmann::json::array({
            {
                {"role", "user"},
                {"parts", nlohmann::json::array({
                    {{"text", text}}
                })}
            }
        })},
        {"generationConfig", {
            {"responseModalities", nlohmann::json::array({"AUDIO"})},
            {"speechConfig", {
                {"voiceConfig", {
                    {"prebuiltVoiceConfig", {
                        {"voiceName", voiceName_}
                    }}
                }}
            }}
        }}
    };

    std::string bodyStr = payload.dump();
    std::string responseBuffer;

    CURL* curl = curl_easy_init();
    if (!curl) return false;

    struct curl_slist* headers = nullptr;
    headers = curl_slist_append(headers, "Content-Type: application/json");
    std::string keyHeader = "x-goog-api-key: " + geminiKey_;
    headers = curl_slist_append(headers, keyHeader.c_str());

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, bodyStr.c_str());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, curlWriteCallback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &responseBuffer);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 25L);
    applySslCertConfig(curl);

    CURLcode res = curl_easy_perform(curl);
    long httpCode = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &httpCode);

    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    if (res != CURLE_OK || httpCode != 200) {
        std::cerr << "[Voice TTS Error] model=" << model
            << " | curl=" << curl_easy_strerror(res)
            << " | HTTP=" << httpCode
            << " | body=" << responseBuffer.substr(0, 300) << "\n";
        return false;
    }

    try {
        nlohmann::json j = nlohmann::json::parse(responseBuffer);
        if (!j.contains("candidates") || !j["candidates"].is_array() || j["candidates"].empty()) {
            return false;
        }
        const auto& parts = j["candidates"][0]["content"]["parts"];
        if (!parts.is_array()) return false;

        for (const auto& part : parts) {
            const nlohmann::json* inlineObj = nullptr;
            if (part.contains("inlineData") && part["inlineData"].is_object()) {
                inlineObj = &part["inlineData"];
            }
            else if (part.contains("inline_data") && part["inline_data"].is_object()) {
                inlineObj = &part["inline_data"];
            }
            if (!inlineObj || !inlineObj->contains("data")) continue;

            std::string b64 = (*inlineObj)["data"].get<std::string>();
            std::string mime = inlineObj->value("mimeType", inlineObj->value("mime_type", std::string("audio/L16;codec=pcm;rate=24000")));
            std::vector<uint8_t> decoded = base64Decode(b64);

            if (unwrapWavIfPresent(decoded, mime, outPcm, outSampleRate, outChannels, outBitsPerSample)) {
                return true;
            }
        }
    }
    catch (const std::exception& e) {
        std::cerr << "[Voice Parse Error] " << e.what() << "\n";
    }
    return false;
}

bool VoiceSystem::synthesizeOpenAI(const std::string& text,
    std::vector<uint8_t>& outPcm, uint32_t& outSampleRate,
    uint16_t& outChannels, uint16_t& outBitsPerSample) {
    nlohmann::json payload = {
        {"model", "tts-1"},
        {"voice", "onyx"},
        {"response_format", "wav"},
        {"input", text}
    };

    std::string bodyStr = payload.dump();
    std::string responseBuffer;

    CURL* curl = curl_easy_init();
    if (!curl) return false;

    struct curl_slist* headers = nullptr;
    headers = curl_slist_append(headers, "Content-Type: application/json");
    std::string authHeader = "Authorization: Bearer " + openaiKey_;
    headers = curl_slist_append(headers, authHeader.c_str());

    curl_easy_setopt(curl, CURLOPT_URL, "https://api.openai.com/v1/audio/speech");
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, bodyStr.c_str());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, curlWriteCallback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &responseBuffer);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 25L);
    applySslCertConfig(curl);

    CURLcode res = curl_easy_perform(curl);
    long httpCode = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &httpCode);

    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    if (res != CURLE_OK || httpCode != 200 || responseBuffer.empty()) {
        return false;
    }

    std::vector<uint8_t> raw(responseBuffer.begin(), responseBuffer.end());
    return unwrapWavIfPresent(raw, "audio/wav", outPcm, outSampleRate, outChannels, outBitsPerSample);
}

void VoiceSystem::playPcmBlocking(std::vector<uint8_t>& pcmBytes, uint32_t sampleRate,
    uint16_t channels, uint16_t bitsPerSample) {
#ifdef _WIN32
    if (pcmBytes.empty()) return;

    // Gentle +18% vocal clarity boost so NEXUS cuts cleanly over arena crowd & combat SFX
    if (bitsPerSample == 16) {
        size_t sampleCount = pcmBytes.size() / 2;
        auto* samples = reinterpret_cast<int16_t*>(pcmBytes.data());
        for (size_t i = 0; i < sampleCount; ++i) {
            float boosted = static_cast<float>(samples[i]) * 1.18f;
            samples[i] = static_cast<int16_t>(std::clamp(boosted, -32767.0f, 32767.0f));
        }
    }

    WAVEFORMATEX wf{};
    wf.wFormatTag = WAVE_FORMAT_PCM;
    wf.nChannels = channels;
    wf.nSamplesPerSec = sampleRate;
    wf.wBitsPerSample = bitsPerSample;
    wf.nBlockAlign = wf.nChannels * (wf.wBitsPerSample / 8);
    wf.nAvgBytesPerSec = wf.nSamplesPerSec * wf.nBlockAlign;

    HWAVEOUT hWaveOut = nullptr;
    if (waveOutOpen(&hWaveOut, WAVE_MAPPER, &wf, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) {
        std::cerr << "[Voice Audio Error] waveOutOpen failed.\n";
        return;
    }

    WAVEHDR hdr{};
    hdr.lpData = reinterpret_cast<LPSTR>(pcmBytes.data());
    hdr.dwBufferLength = static_cast<DWORD>(pcmBytes.size());

    if (waveOutPrepareHeader(hWaveOut, &hdr, sizeof(WAVEHDR)) == MMSYSERR_NOERROR) {
        waveOutWrite(hWaveOut, &hdr, sizeof(WAVEHDR));
        while ((hdr.dwFlags & WHDR_DONE) == 0) {
            if (!running_.load() || cancelPlayback_.load()) {
                waveOutReset(hWaveOut);
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(15));
        }
        waveOutUnprepareHeader(hWaveOut, &hdr, sizeof(WAVEHDR));
    }

    waveOutClose(hWaveOut);
#else
    (void)pcmBytes; (void)sampleRate; (void)channels; (void)bitsPerSample;
#endif
}