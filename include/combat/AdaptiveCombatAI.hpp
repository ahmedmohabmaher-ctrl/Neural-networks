#pragma once
#include <nlohmann/json.hpp>
#include <algorithm>
#include <string>
#include <unordered_map>

enum class CombatAction {
    LightPunch,
    HeavyPunch,
    Kick,
    Block,
    Dodge
};

struct EnemyAdaptationWeights {
    float blockHeavyBias = 0.25f;   // 0.0 to 0.90
    float counterWindowBonus = 0.0f;
    float aggressionLevel = 0.50f;
    bool spamAlertTriggered = false;
    std::string spammedAttack;
};

class AdaptiveCombatAI {
public:
    void recordPlayerAction(CombatAction action) {
        totalActions_++;
        actionCounts_[action]++;

        if (action == lastAction_) {
            consecutiveSameAction_++;
        }
        else {
            lastAction_ = action;
            consecutiveSameAction_ = 1;
        }
        recomputeAdaptation();
    }

    void recordMatchOutcome(bool playerWon) {
        if (playerWon) wins_++;
        else losses_++;
    }

    void setPlayerHealth(int hp) {
        playerHealth_ = std::clamp(hp, 0, 100);
    }

    EnemyAdaptationWeights getWeights() const { return weights_; }

    bool consumeSpamAlert(std::string& outAttackName) {
        if (!weights_.spamAlertTriggered) return false;
        outAttackName = weights_.spammedAttack;
        weights_.spamAlertTriggered = false;
        return true;
    }

    std::string getFavoriteAttack() const {
        int light = getCount(CombatAction::LightPunch);
        int heavy = getCount(CombatAction::HeavyPunch);
        int kick = getCount(CombatAction::Kick);
        if (heavy >= light && heavy >= kick) return "heavy_punch";
        if (kick >= light && kick >= heavy)  return "kick";
        return "light_punch";
    }

    nlohmann::json buildGameStateJson(const std::string& currentEvent,
        const std::string& location) const {
        return {
            {"player", {
                {"health", playerHealth_},
                {"wins", wins_},
                {"losses", losses_},
                {"favorite_attack", getFavoriteAttack()},
                {"block_ratio", totalActions_ > 0
                    ? static_cast<float>(getCount(CombatAction::Block)) / totalActions_
                    : 0.0f}
            }},
            {"current_event", currentEvent},
            {"enemy_adaptation", {
                {"block_heavy_bias", weights_.blockHeavyBias},
                {"aggression", weights_.aggressionLevel}
            }},
            {"location", location}
        };
    }

private:
    int getCount(CombatAction a) const {
        auto it = actionCounts_.find(a);
        return it != actionCounts_.end() ? it->second : 0;
    }

    static std::string actionToString(CombatAction a) {
        switch (a) {
        case CombatAction::LightPunch: return "light_punch";
        case CombatAction::HeavyPunch: return "heavy_punch";
        case CombatAction::Kick:       return "kick";
        case CombatAction::Block:      return "block";
        case CombatAction::Dodge:      return "dodge";
        }
        return "unknown";
    }

    void recomputeAdaptation() {
        if (totalActions_ < 4) return;

        float heavyRatio = static_cast<float>(getCount(CombatAction::HeavyPunch)) / totalActions_;
        float defenseRatio = static_cast<float>(
            getCount(CombatAction::Block) + getCount(CombatAction::Dodge)) / totalActions_;

        // Punish heavy punch spam by tightening block and counter bias
        weights_.blockHeavyBias = std::clamp(0.20f + heavyRatio * 1.1f, 0.20f, 0.88f);
        weights_.counterWindowBonus = std::clamp(heavyRatio * 0.4f, 0.0f, 0.35f);

        // Increase aggression if the player turtles defensively
        weights_.aggressionLevel = std::clamp(0.45f + defenseRatio * 0.6f, 0.30f, 0.95f);

        if (consecutiveSameAction_ >= 3 &&
            (lastAction_ == CombatAction::HeavyPunch ||
                lastAction_ == CombatAction::LightPunch ||
                lastAction_ == CombatAction::Kick)) {
            weights_.spamAlertTriggered = true;
            weights_.spammedAttack = actionToString(lastAction_);
            consecutiveSameAction_ = 0; // Reset until next streak
        }
    }

    int playerHealth_ = 100;
    int wins_ = 0;
    int losses_ = 0;
    int totalActions_ = 0;
    int consecutiveSameAction_ = 0;
    CombatAction lastAction_ = CombatAction::LightPunch;
    std::unordered_map<CombatAction, int> actionCounts_;
    EnemyAdaptationWeights weights_;
};