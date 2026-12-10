#include "nexus/NexusAI.hpp"

#include <curl/curl.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>

namespace {

    size_t curlWriteCallback(void* contents, size_t size, size_t nmemb, void* userp) {
        size_t totalSize = size * nmemb;
        auto* out = static_cast<std::string*>(userp);
        out->append(static_cast<const char*>(contents), totalSize);
        return totalSize;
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

    std::string extractJsonObject(const std::string& raw) {
        std::string cleaned = raw;
        // Strip markdown code fences if present
        size_t fenceStart = cleaned.find("```");
        if (fenceStart != std::string::npos) {
            size_t nl = cleaned.find('\n', fenceStart);
            if (nl != std::string::npos) {
                cleaned = cleaned.substr(nl + 1);
            }
            size_t fenceEnd = cleaned.rfind("```");
            if (fenceEnd != std::string::npos) {
                cleaned = cleaned.substr(0, fenceEnd);
            }
        }

        size_t firstBrace = cleaned.find('{');
        size_t lastBrace = cleaned.rfind('}');
        if (firstBrace != std::string::npos && lastBrace != std::string::npos && lastBrace > firstBrace) {
            return cleaned.substr(firstBrace, lastBrace - firstBrace + 1);
        }
        return cleaned;
    }

} // namespace

NexusAI::NexusAI(const std::string& configPath, const std::string& memoryPath)
    : configPath_(configPath), memoryPath_(memoryPath) {
    curl_global_init(CURL_GLOBAL_DEFAULT);
    loadConfig(configPath_);
    loadMemory();

    std::string geminiKey = readEnvVar("GEMINI_API_KEY");
    std::string openaiKey = readEnvVar("OPENAI_API_KEY");

    if (!geminiKey.empty()) {
        apiKey_ = geminiKey;
        usingGemini_ = true;
        endpointUrl_ = "https://generativelanguage.googleapis.com/v1beta/openai/chat/completions";

        std::string cfgModel = config_.value("model", std::string(""));
        if (cfgModel.empty() || cfgModel.rfind("gpt", 0) == 0) {
            modelName_ = "gemini-3.8-flash";
        }
        else {
            modelName_ = cfgModel;
        }
    }
    else if (!openaiKey.empty()) {
        apiKey_ = openaiKey;
        usingGemini_ = false;
        endpointUrl_ = "https://api.openai.com/v1/chat/completions";
        modelName_ = config_.value("model", std::string("gpt-4o-mini"));
    }
    else {
        apiKey_.clear();
        usingGemini_ = true;
        endpointUrl_ = "https://generativelanguage.googleapis.com/v1beta/openai/chat/completions";
        modelName_ = "gemini-3.8-flash";
    }

    std::cout << "[NEXUS] Provider: " << (usingGemini_ ? "Gemini" : "OpenAI")
        << " | Model: " << modelName_
        << " | API Key: " << (apiKey_.empty() ? "MISSING (restart VS after setting GEMINI_API_KEY)" : ("LOADED (len=" + std::to_string(apiKey_.size()) + ")"))
        << "\n";
}

NexusAI::~NexusAI() {
    stop();
    saveMemory();
    curl_global_cleanup();
}

void NexusAI::start() {
    if (running_.exchange(true)) return;
    worker_ = std::thread(&NexusAI::workerLoop, this);
}

void NexusAI::stop() {
    if (!running_.exchange(false)) return;
    cv_.notify_all();
    if (worker_.joinable()) {
        worker_.join();
    }
}

void NexusAI::sendPlayerMessage(const std::string& message, const nlohmann::json& gameState) {
    RequestJob job;
    job.userContent = "Player says: \"" + message + "\"\nGameState: " + gameState.dump();
    job.fallbackKey = "connection_error";
    job.gameState = gameState;
    job.isPlayerMessage = true;

    {
        std::lock_guard<std::mutex> lock(queueMtx_);
        if (requestQueue_.size() >= 4) {
            requestQueue_.pop();
        }
        requestQueue_.push(std::move(job));
    }
    cv_.notify_one();
}

void NexusAI::sendGameplayEvent(const std::string& eventName, const nlohmann::json& gameState) {
    RequestJob job;
    job.userContent = "Gameplay Event: " + eventName + "\nGameState: " + gameState.dump();
    job.fallbackKey = eventName;
    job.gameState = gameState;
    job.isPlayerMessage = false;

    {
        std::lock_guard<std::mutex> lock(queueMtx_);
        if (requestQueue_.size() >= 3) {
            requestQueue_.pop();
        }
        requestQueue_.push(std::move(job));
    }
    cv_.notify_one();
}

bool NexusAI::pollResponse(NexusResponse& out) {
    std::lock_guard<std::mutex> lock(respMtx_);
    if (responseQueue_.empty()) return false;
    out = std::move(responseQueue_.front());
    responseQueue_.pop();
    return true;
}

RelationshipState NexusAI::getRelationship() const {
    std::lock_guard<std::mutex> lock(relMtx_);
    return relationship_;
}

void NexusAI::loadConfig(const std::string& path) {
    std::ifstream f(path);
    if (!f.is_open()) {
        std::cerr << "[NEXUS] Warning: Could not open config file: " << path << "\n";
        config_ = nlohmann::json::object();
        return;
    }
    try {
        f >> config_;
    }
    catch (const std::exception& e) {
        std::cerr << "[NEXUS] Warning: Failed to parse config JSON: " << e.what() << "\n";
        config_ = nlohmann::json::object();
    }
}

void NexusAI::loadMemory() {
    std::ifstream f(memoryPath_);
    if (!f.is_open()) return;
    try {
        nlohmann::json j;
        f >> j;
        std::lock_guard<std::mutex> lock(relMtx_);
        if (j.contains("relationship") && j["relationship"].is_object()) {
            const auto& r = j["relationship"];
            relationship_.trust = std::clamp(r.value("trust", relationship_.trust), 0, 100);
            relationship_.respect = std::clamp(r.value("respect", relationship_.respect), 0, 100);
            relationship_.hostility = std::clamp(r.value("hostility", relationship_.hostility), 0, 100);
            relationship_.curiosity = std::clamp(r.value("curiosity", relationship_.curiosity), 0, 100);
        }
        if (j.contains("short_term_memory") && j["short_term_memory"].is_array()) {
            shortTermMemory_.clear();
            for (const auto& item : j["short_term_memory"]) {
                if (item.is_object() && item.contains("role") && item.contains("content")) {
                    shortTermMemory_.push_back({
                        item.value("role", std::string("user")),
                        item.value("content", std::string(""))
                        });
                }
            }
            while (shortTermMemory_.size() > 8) shortTermMemory_.pop_front();
        }
    }
    catch (const std::exception& e) {
        std::cerr << "[NEXUS] Warning: Could not load memory file: " << e.what() << "\n";
    }
}

void NexusAI::saveMemory() const {
    try {
        std::filesystem::path p(memoryPath_);
        if (p.has_parent_path()) {
            std::filesystem::create_directories(p.parent_path());
        }

        nlohmann::json j;
        {
            std::lock_guard<std::mutex> lock(relMtx_);
            j["relationship"] = {
                {"trust",     relationship_.trust},
                {"respect",   relationship_.respect},
                {"hostility", relationship_.hostility},
                {"curiosity", relationship_.curiosity}
            };
            nlohmann::json mem = nlohmann::json::array();
            for (const auto& m : shortTermMemory_) {
                mem.push_back({ {"role", m.role}, {"content", m.content} });
            }
            j["short_term_memory"] = mem;
        }

        std::ofstream out(memoryPath_);
        if (out.is_open()) {
            out << j.dump(2);
        }
    }
    catch (const std::exception& e) {
        std::cerr << "[NEXUS] Warning: Could not save memory file: " << e.what() << "\n";
    }
}

std::string NexusAI::buildSystemPrompt() const {
    std::string basePrompt;
    if (config_.contains("system_prompt") && config_["system_prompt"].is_string()) {
        basePrompt = config_["system_prompt"].get<std::string>();
    }
    else {
        basePrompt =
            "You are NEXUS, the sarcastic, sharp-tongued Egyptian AI overseer of NEURAL ARENA. "
            "Always reply in natural, witty Egyptian Arabic (1-2 short punchy sentences max). "
            "React directly to the player's trash talk, compliments, or fight performance.";
    }

    RelationshipState rel = getRelationship();
    std::ostringstream oss;
    oss << basePrompt << "\n\n"
        << "Current relationship metrics (0-100): "
        << "trust=" << rel.trust
        << ", respect=" << rel.respect
        << ", hostility=" << rel.hostility
        << ", curiosity=" << rel.curiosity << ".\n"
        << "Respond ONLY with a valid JSON object matching this schema:\n"
        << "{\n"
        << "  \"dialogue\": \"Short Egyptian Arabic reply\",\n"
        << "  \"emotion\": \"neutral|amused|irritated|impressed|calculating\",\n"
        << "  \"animation\": \"idle|taunt|laugh|glare\",\n"
        << "  \"voice_style\": \"calm|sarcastic|angry|amused\",\n"
        << "  \"action\": \"none\",\n"
        << "  \"relationship_delta\": {\"trust\": 0, \"respect\": 0, \"hostility\": 0, \"curiosity\": 0}\n"
        << "}";
    return oss.str();
}

NexusResponse NexusAI::makeFallback(const std::string& key) const {
    NexusResponse r;
    r.isFallback = true;
    r.emotion = "irritated";
    r.animation = "idle";
    r.voiceStyle = "sarcastic";
    r.action = "none";

    if (config_.contains("offline_fallbacks") && config_["offline_fallbacks"].is_object()) {
        const auto& fb = config_["offline_fallbacks"];
        if (fb.contains(key) && fb[key].is_string()) {
            r.dialogue = fb[key].get<std::string>();
            return r;
        }
        if (fb.contains("connection_error") && fb["connection_error"].is_string()) {
            r.dialogue = fb["connection_error"].get<std::string>();
            return r;
        }
        if (fb.contains("default") && fb["default"].is_string()) {
            r.dialogue = fb["default"].get<std::string>();
            return r;
        }
    }

    r.dialogue = "الإشارة ضعيفة دلوقتي... بس لسه مراقبك في الحلبة.";
    return r;
}

void NexusAI::workerLoop() {
    while (running_.load()) {
        RequestJob job;
        {
            std::unique_lock<std::mutex> lock(queueMtx_);
            cv_.wait(lock, [this]() { return !running_.load() || !requestQueue_.empty(); });
            if (!running_.load()) break;
            job = std::move(requestQueue_.front());
            requestQueue_.pop();
        }

        NexusResponse resp = callAPI(job);
        {
            std::lock_guard<std::mutex> lock(respMtx_);
            responseQueue_.push(std::move(resp));
        }
    }
}

NexusResponse NexusAI::callAPI(const RequestJob& job) {
    if (apiKey_.empty()) {
        std::cerr << "[NEXUS API Error] No GEMINI_API_KEY (or OPENAI_API_KEY) found in process environment.\n";
        return makeFallback(job.fallbackKey);
    }

    nlohmann::json messages = nlohmann::json::array();
    messages.push_back({ {"role", "system"}, {"content", buildSystemPrompt()} });

    {
        std::lock_guard<std::mutex> lock(relMtx_);
        for (const auto& turn : shortTermMemory_) {
            messages.push_back({ {"role", turn.role}, {"content", turn.content} });
        }
    }
    messages.push_back({ {"role", "user"}, {"content", job.userContent} });

    nlohmann::json payload = {
        {"model", modelName_},
        {"response_format", {{"type", "json_object"}}},
        {"temperature", 0.8},
        {"messages", messages}
    };

    std::string payloadStr = payload.dump();
    std::string responseBuffer;

    CURL* curl = curl_easy_init();
    if (!curl) return makeFallback(job.fallbackKey);

    struct curl_slist* headers = nullptr;
    headers = curl_slist_append(headers, "Content-Type: application/json");
    std::string authHeader = "Authorization: Bearer " + apiKey_;
    headers = curl_slist_append(headers, authHeader.c_str());

    curl_easy_setopt(curl, CURLOPT_URL, endpointUrl_.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, payloadStr.c_str());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, curlWriteCallback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &responseBuffer);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 25L);
#ifdef CURLSSLOPT_NATIVE_CA
    curl_easy_setopt(curl, CURLOPT_SSL_OPTIONS, CURLSSLOPT_NATIVE_CA);
#endif

    CURLcode res = curl_easy_perform(curl);
    long httpCode = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &httpCode);

    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    if (res != CURLE_OK || httpCode != 200) {
        std::cerr << "[NEXUS API Error] curl=" << curl_easy_strerror(res)
            << " | HTTP=" << httpCode
            << " | model=" << modelName_
            << " | keyLen=" << apiKey_.size()
            << " | body=" << responseBuffer << "\n";
        return makeFallback(job.fallbackKey);
    }

    try {
        nlohmann::json apiJson = nlohmann::json::parse(responseBuffer);
        if (!apiJson.contains("choices") || !apiJson["choices"].is_array() || apiJson["choices"].empty()) {
            std::cerr << "[NEXUS Parse Error] Missing choices in response: " << responseBuffer << "\n";
            return makeFallback(job.fallbackKey);
        }

        const auto& msg = apiJson["choices"][0]["message"];
        std::string content;
        if (msg.contains("content") && msg["content"].is_string()) {
            content = msg["content"].get<std::string>();
        }
        if (content.empty()) {
            return makeFallback(job.fallbackKey);
        }

        NexusResponse out;
        out.isFallback = false;

        try {
            nlohmann::json parsed = nlohmann::json::parse(extractJsonObject(content));
            out.dialogue = parsed.value("dialogue", std::string(""));
            out.emotion = parsed.value("emotion", std::string("neutral"));
            out.animation = parsed.value("animation", std::string("idle"));
            out.voiceStyle = parsed.contains("voice_style")
                ? parsed.value("voice_style", std::string("calm"))
                : parsed.value("voiceStyle", std::string("calm"));
            out.action = parsed.value("action", std::string("none"));

            if (parsed.contains("relationship_delta") && parsed["relationship_delta"].is_object()) {
                const auto& d = parsed["relationship_delta"];
                std::lock_guard<std::mutex> lock(relMtx_);
                relationship_.trust = std::clamp(relationship_.trust + d.value("trust", 0), 0, 100);
                relationship_.respect = std::clamp(relationship_.respect + d.value("respect", 0), 0, 100);
                relationship_.hostility = std::clamp(relationship_.hostility + d.value("hostility", 0), 0, 100);
                relationship_.curiosity = std::clamp(relationship_.curiosity + d.value("curiosity", 0), 0, 100);
            }
        }
        catch (...) {
            // If Gemini returned plain dialogue text instead of JSON, still show its live reply
            out.dialogue = trimString(content);
        }

        if (out.dialogue.empty()) {
            return makeFallback(job.fallbackKey);
        }

        {
            std::lock_guard<std::mutex> lock(relMtx_);
            shortTermMemory_.push_back({ "user", job.userContent });
            shortTermMemory_.push_back({ "assistant", out.dialogue });
            while (shortTermMemory_.size() > 8) shortTermMemory_.pop_front();
        }
        saveMemory();
        return out;

    }
    catch (const std::exception& e) {
        std::cerr << "[NEXUS Parse Error] " << e.what() << " | raw=" << responseBuffer << "\n";
        return makeFallback(job.fallbackKey);
    }
}