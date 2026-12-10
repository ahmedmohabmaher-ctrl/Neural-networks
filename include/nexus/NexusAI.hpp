#pragma once
#include <nlohmann/json.hpp>

#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <queue>
#include <string>
#include <thread>

struct RelationshipState {
    int trust = 20;
    int respect = 20;
    int hostility = 35;
    int curiosity = 50;
};

struct NexusResponse {
    std::string dialogue;
    std::string emotion = "neutral";
    std::string animation = "idle";
    std::string voiceStyle = "calm";
    std::string action = "none";
    bool isFallback = false;
};

class NexusAI {
public:
    NexusAI(const std::string& configPath, const std::string& memoryPath);
    ~NexusAI();

    NexusAI(const NexusAI&) = delete;
    NexusAI& operator=(const NexusAI&) = delete;

    void start();
    void stop();

    void sendPlayerMessage(const std::string& message, const nlohmann::json& gameState);
    void sendGameplayEvent(const std::string& eventName, const nlohmann::json& gameState);

    bool pollResponse(NexusResponse& out);
    RelationshipState getRelationship() const;

private:
    struct RequestJob {
        std::string userContent;
        std::string fallbackKey;
        nlohmann::json gameState;
        bool isPlayerMessage = false;
    };

    struct MemoryTurn {
        std::string role;
        std::string content;
    };

    void workerLoop();
    NexusResponse callAPI(const RequestJob& job);
    NexusResponse makeFallback(const std::string& key) const;
    std::string buildSystemPrompt() const;
    void loadConfig(const std::string& path);
    void loadMemory();
    void saveMemory() const;

    std::string configPath_;
    std::string memoryPath_;
    nlohmann::json config_;

    std::string apiKey_;
    std::string endpointUrl_;
    std::string modelName_;
    bool usingGemini_ = true;

    mutable std::mutex relMtx_;
    RelationshipState relationship_;
    std::deque<MemoryTurn> shortTermMemory_;

    std::mutex queueMtx_;
    std::condition_variable cv_;
    std::queue<RequestJob> requestQueue_;

    std::mutex respMtx_;
    std::queue<NexusResponse> responseQueue_;

    std::atomic<bool> running_{ false };
    std::thread worker_;
};