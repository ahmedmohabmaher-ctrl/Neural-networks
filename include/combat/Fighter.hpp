#pragma once
#include "graphics/ProceduralMesh.hpp"
#include <glad/glad.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

enum class FighterState {
    Idle,
    Move,
    LightPunch,
    HeavyPunch,
    Kick,
    SpecialOverdrive,
    Block,
    Dodge,
    HitStun,
    Defeated
};

struct FighterPreset {
    std::string name;
    std::string role;
    std::string perk;
    float maxHp;
    float moveSpeed;
    float damageMult;
    float blockMitigation; // e.g., 0.80 blocks 80% damage
    float staminaRegen;
    float bulkScale;
    glm::vec3 suitColor;
    glm::vec3 armorColor;
    glm::vec3 accentColor;
};

inline std::vector<FighterPreset> getPlayableRoster() {
    return {
        {"KAI-09", "Neural Vanguard", "Balanced speed, combos & fast stamina recovery",
         320.0f, 5.4f, 1.05f, 0.80f, 26.0f, 1.00f,
         {0.10f, 0.14f, 0.22f}, {0.20f, 0.28f, 0.40f}, {0.05f, 0.90f, 1.00f}},

        {"TITAN-X", "Heavy Juggernaut", "Huge 450 HP armor & devastating Heavy/Overdrive hits",
         450.0f, 4.4f, 1.25f, 0.85f, 20.0f, 1.18f,
         {0.14f, 0.13f, 0.12f}, {0.32f, 0.28f, 0.20f}, {1.00f, 0.72f, 0.12f}},

        {"SPECTRE", "Cyber Phantom", "Blazing 6.5 speed, long dodge dash & rapid combos",
         270.0f, 6.5f, 1.00f, 0.75f, 32.0f, 0.92f,
         {0.12f, 0.08f, 0.18f}, {0.22f, 0.14f, 0.34f}, {0.78f, 0.25f, 1.00f}},

        {"VALKYRIE", "Aegis Sentinel", "90% shield block & rapid Overdrive energy charge",
         360.0f, 5.6f, 1.10f, 0.90f, 25.0f, 0.98f,
         {0.08f, 0.16f, 0.14f}, {0.18f, 0.34f, 0.30f}, {0.12f, 1.00f, 0.62f}}
    };
}

inline std::vector<FighterPreset> getOpponentRoster() {
    return {
        {"THE BRAWLER", "Aggressive Rusher", "Relentless close-range pressure",
         220.0f, 3.8f, 0.85f, 0.65f, 18.0f, 1.06f,
         {0.22f, 0.08f, 0.10f}, {0.38f, 0.14f, 0.16f}, {1.00f, 0.22f, 0.28f}},

        {"THE GUARDIAN", "Fortress Counterer", "Blocks frequently and punishes openings",
         280.0f, 3.2f, 0.90f, 0.85f, 20.0f, 1.14f,
         {0.10f, 0.14f, 0.22f}, {0.26f, 0.32f, 0.44f}, {0.35f, 0.65f, 1.00f}},

        {"THE TECHNICIAN", "Precision Striker", "Fast footwork, kicks and evasive rhythm",
         240.0f, 4.7f, 0.95f, 0.70f, 24.0f, 0.94f,
         {0.16f, 0.16f, 0.08f}, {0.32f, 0.30f, 0.14f}, {1.00f, 0.92f, 0.18f}},

        {"THE BERSERKER", "Unstable Fury", "Gets faster and deadlier below 50% HP",
         300.0f, 4.3f, 1.05f, 0.55f, 24.0f, 1.12f,
         {0.24f, 0.10f, 0.05f}, {0.42f, 0.18f, 0.08f}, {1.00f, 0.42f, 0.05f}},

        {"THE PROTOTYPE", "NEXUS Apex AI", "Learns your attack habits in real time",
         360.0f, 4.6f, 1.10f, 0.80f, 26.0f, 1.04f,
         {0.18f, 0.18f, 0.22f}, {0.72f, 0.74f, 0.80f}, {1.00f, 0.12f, 0.68f}}
    };
}

struct HitResult {
    bool landed = false;
    bool blocked = false;
    bool perfectBlocked = false;
    bool dodged = false;
    float damage = 0.0f;
    glm::vec3 impactPos{ 0.0f };
    glm::vec3 sparkColor{ 1.0f };
};

struct Fighter {
    FighterPreset preset = getPlayableRoster()[0];
    glm::vec3 position{ 0.0f, 0.0f, 0.0f };
    float yaw = 0.0f;

    float health = 320.0f;
    float maxHealth = 320.0f;
    float stamina = 100.0f;
    float energy = 25.0f; // 0..100 for [U] Overdrive Special

    int comboCount = 0;
    float comboTimer = 0.0f;

    FighterState state = FighterState::Idle;
    float stateTimer = 0.0f;
    float stateDuration = 0.0f;
    bool hitApplied = false;
    float walkPhase = 0.0f;
    float flashTimer = 0.0f;
    float blockHoldTime = 0.0f;
    float invulnTimer = 0.0f;
    glm::vec3 dodgeDir{ 0.0f, 0.0f, -1.0f };

    std::string activeMoveBanner;
    float bannerTimer = 0.0f;

    void applyPreset(const FighterPreset& p) {
        preset = p;
        maxHealth = p.maxHp;
        health = p.maxHp;
    }

    bool canAct() const {
        return state == FighterState::Idle || state == FighterState::Move || state == FighterState::Block;
    }

    void setBanner(const std::string& text) {
        activeMoveBanner = text;
        bannerTimer = 1.25f;
    }

    bool triggerAttack(FighterState atk) {
        if (!canAct()) return false;
        if (atk == FighterState::SpecialOverdrive) {
            if (energy < 50.0f) return false;
            energy -= 50.0f;
            state = FighterState::SpecialOverdrive;
            stateTimer = 0.0f;
            stateDuration = 0.68f;
            hitApplied = false;
            setBanner("OVERDRIVE PULSE!");
            return true;
        }

        float cost = (atk == FighterState::LightPunch) ? 10.0f
            : (atk == FighterState::HeavyPunch) ? 20.0f : 15.0f;
        if (stamina < cost) return false;

        stamina -= cost;
        state = atk;
        stateTimer = 0.0f;
        hitApplied = false;
        stateDuration = (atk == FighterState::LightPunch) ? 0.30f
            : (atk == FighterState::HeavyPunch) ? 0.56f : 0.44f;

        if (atk == FighterState::LightPunch) setBanner("QUICK JAB");
        else if (atk == FighterState::HeavyPunch) setBanner("HEAVY BREAKER");
        else if (atk == FighterState::Kick) setBanner("CYBER KICK");
        return true;
    }

    bool triggerDodge(const glm::vec3& dir) {
        if (!canAct() || stamina < 18.0f) return false;
        stamina -= 18.0f;
        state = FighterState::Dodge;
        stateTimer = 0.0f;
        stateDuration = 0.30f;
        invulnTimer = 0.32f;
        dodgeDir = (glm::length(dir) > 0.1f)
            ? glm::normalize(dir)
            : glm::vec3(-std::sin(yaw), 0.0f, -std::cos(yaw));
        setBanner("PHASE DODGE");
        return true;
    }

    void reset(const glm::vec3& spawnPos, float facingYaw) {
        position = spawnPos;
        yaw = facingYaw;
        maxHealth = preset.maxHp;
        health = maxHealth;
        stamina = 100.0f;
        energy = 30.0f;
        comboCount = 0;
        comboTimer = 0.0f;
        state = FighterState::Idle;
        stateTimer = 0.0f;
        hitApplied = false;
        flashTimer = 0.0f;
        invulnTimer = 0.0f;
        blockHoldTime = 0.0f;
        activeMoveBanner.clear();
        bannerTimer = 0.0f;
    }

    void update(float dt) {
        flashTimer = std::max(0.0f, flashTimer - dt);
        invulnTimer = std::max(0.0f, invulnTimer - dt);
        bannerTimer = std::max(0.0f, bannerTimer - dt);
        if (comboTimer > 0.0f) {
            comboTimer -= dt;
            if (comboTimer <= 0.0f) comboCount = 0;
        }

        if (state == FighterState::Defeated) {
            stateTimer += dt;
            return;
        }

        if (state == FighterState::Block) {
            blockHoldTime += dt;
            stamina = std::min(100.0f, stamina + preset.staminaRegen * 0.35f * dt);
        }
        else {
            blockHoldTime = 0.0f;
        }

        if (state == FighterState::Idle || state == FighterState::Move) {
            stamina = std::min(100.0f, stamina + preset.staminaRegen * dt);
        }

        if (state == FighterState::Dodge) {
            position += dodgeDir * (preset.moveSpeed * 2.4f) * dt;
            if (glm::length(position) > 8.7f) position = glm::normalize(position) * 8.7f;
        }

        if (state == FighterState::LightPunch || state == FighterState::HeavyPunch ||
            state == FighterState::Kick || state == FighterState::SpecialOverdrive ||
            state == FighterState::Dodge || state == FighterState::HitStun) {
            stateTimer += dt;
            if (stateTimer >= stateDuration) {
                state = FighterState::Idle;
                stateTimer = 0.0f;
            }
        }
    }

    HitResult checkAttackHit(Fighter& target) {
        HitResult result;
        if (hitApplied) return result;
        if (state != FighterState::LightPunch && state != FighterState::HeavyPunch &&
            state != FighterState::Kick && state != FighterState::SpecialOverdrive) {
            return result;
        }

        float progress = stateTimer / std::max(0.01f, stateDuration);
        if (progress < 0.32f || progress > 0.68f) return result;

        float reach = (state == FighterState::SpecialOverdrive) ? 3.25f
            : (state == FighterState::Kick) ? 2.25f
            : (state == FighterState::HeavyPunch) ? 2.05f : 1.85f;

        float dist = glm::length(target.position - position);
        if (dist > reach) return result;

        hitApplied = true;
        result.impactPos = (position + target.position) * 0.5f + glm::vec3(0.0f, 1.35f, 0.0f);

        if (target.invulnTimer > 0.0f) {
            result.dodged = true;
            target.setBanner("EVADED!");
            target.energy = std::min(100.0f, target.energy + 12.0f);
            return result;
        }

        float baseDmg = (state == FighterState::LightPunch) ? 14.0f
            : (state == FighterState::Kick) ? 20.0f
            : (state == FighterState::HeavyPunch) ? 30.0f : 56.0f;

        // Berserker passive boosts damage below 50% HP
        float rageBonus = (preset.name == "THE BERSERKER" && health < maxHealth * 0.5f) ? 1.30f : 1.0f;
        float comboBonus = 1.0f + std::min(comboCount, 6) * 0.08f;
        float rawDamage = baseDmg * preset.damageMult * rageBonus * comboBonus;

        bool blocked = (target.state == FighterState::Block);
        bool perfect = blocked && (target.blockHoldTime <= 0.24f);

        float finalDmg = rawDamage;
        if (perfect) {
            finalDmg = rawDamage * 0.05f;
            target.energy = std::min(100.0f, target.energy + 22.0f);
            target.setBanner("PERFECT GUARD!");
        }
        else if (blocked) {
            finalDmg = rawDamage * (1.0f - target.preset.blockMitigation);
            target.energy = std::min(100.0f, target.energy + 8.0f);
        }
        else {
            comboCount++;
            comboTimer = 2.6f;
            energy = std::min(100.0f, energy + (state == FighterState::SpecialOverdrive ? 0.0f : 15.0f));
        }

        target.health = std::max(0.0f, target.health - finalDmg);
        target.flashTimer = 0.16f;

        // Knockback impulse
        glm::vec3 pushDir = (dist > 0.05f) ? glm::normalize(target.position - position) : glm::vec3(0, 0, -1);
        float pushAmt = (state == FighterState::SpecialOverdrive) ? 1.55f
            : (state == FighterState::HeavyPunch) ? 0.65f : 0.28f;
        if (blocked) pushAmt *= 0.4f;
        target.position += pushDir * pushAmt;
        if (glm::length(target.position) > 8.8f) target.position = glm::normalize(target.position) * 8.8f;

        if (target.health <= 0.0f) {
            target.state = FighterState::Defeated;
            target.stateTimer = 0.0f;
        }
        else if (!blocked) {
            target.state = FighterState::HitStun;
            target.stateTimer = 0.0f;
            target.stateDuration = (state == FighterState::SpecialOverdrive) ? 0.45f : 0.24f;
        }

        result.landed = true;
        result.blocked = blocked;
        result.perfectBlocked = perfect;
        result.damage = finalDmg;
        result.sparkColor = perfect ? glm::vec3(0.2f, 1.0f, 0.9f)
            : blocked ? glm::vec3(0.4f, 0.7f, 1.0f)
            : preset.accentColor;
        return result;
    }

    void draw(GLuint shaderProg, const MeshLibrary& meshes, float timeNow) const {
        auto emitPart = [&](const Mesh& mesh, const glm::mat4& m,
            const glm::vec3& baseCol, const glm::vec3& emissive,
            float metallic = 0.65f, float roughness = 0.32f) {
                glUniformMatrix4fv(glGetUniformLocation(shaderProg, "uModel"), 1, GL_FALSE, glm::value_ptr(m));
                glm::vec3 c = (flashTimer > 0.0f) ? glm::vec3(1.0f, 0.35f, 0.35f) : baseCol;
                glm::vec3 em = (flashTimer > 0.0f) ? glm::vec3(1.2f, 0.25f, 0.25f) : emissive;
                glUniform3fv(glGetUniformLocation(shaderProg, "uBaseColor"), 1, glm::value_ptr(c));
                glUniform3fv(glGetUniformLocation(shaderProg, "uEmissive"), 1, glm::value_ptr(em));
                glUniform1f(glGetUniformLocation(shaderProg, "uMetallic"), metallic);
                glUniform1f(glGetUniformLocation(shaderProg, "uRoughness"), roughness);
                glUniform3fv(glGetUniformLocation(shaderProg, "uRimColor"), 1, glm::value_ptr(preset.accentColor));
                glUniform1i(glGetUniformLocation(shaderProg, "uMaterialType"), 0);
                mesh.draw();
            };

        float bulk = preset.bulkScale;
        float breath = (state == FighterState::Idle) ? std::sin(timeNow * 3.8f) * 0.025f : 0.0f;
        float atkPhase = (stateDuration > 0.0f) ? std::sin((stateTimer / stateDuration) * 3.14159f) : 0.0f;

        glm::mat4 root = glm::translate(glm::mat4(1.0f), position + glm::vec3(0.0f, breath, 0.0f));
        root = glm::rotate(root, yaw, glm::vec3(0.0f, 1.0f, 0.0f));

        // Torso twist for dynamic martial arts silhouette
        float torsoTwist = 0.0f;
        if (state == FighterState::LightPunch) torsoTwist = -0.35f * atkPhase;
        else if (state == FighterState::HeavyPunch) torsoTwist = 0.55f * atkPhase;
        else if (state == FighterState::Kick) torsoTwist = -0.45f * atkPhase;
        else if (state == FighterState::SpecialOverdrive) torsoTwist = stateTimer * 12.0f;

        if (state == FighterState::Defeated) {
            float fall = std::min(1.0f, stateTimer * 2.3f);
            root = glm::translate(root, glm::vec3(0.0f, 0.22f * fall, -0.55f * fall));
            root = glm::rotate(root, -1.48f * fall, glm::vec3(1.0f, 0.0f, 0.0f));
        }
        else if (state == FighterState::HitStun) {
            root = glm::rotate(root, -0.26f * atkPhase, glm::vec3(1.0f, 0.0f, 0.0f));
        }
        else if (state == FighterState::Dodge) {
            root = glm::rotate(root, 0.22f, glm::vec3(1.0f, 0.0f, 0.0f));
        }

        glm::mat4 upperBody = glm::rotate(root, torsoTwist, glm::vec3(0.0f, 1.0f, 0.0f));

        // Pelvis / Waist Core
        emitPart(meshes.cylinder,
            glm::scale(glm::translate(root, { 0.0f, 0.88f, 0.0f }), { 0.42f * bulk, 0.22f, 0.30f * bulk }),
            preset.suitColor, { 0, 0, 0 }, 0.5f, 0.45f);

        // Sculpted Tapered Cyber-Torso + Chest Armor + Glowing Reactor Core
        emitPart(meshes.taperedTorso,
            glm::scale(glm::translate(upperBody, { 0.0f, 1.24f, 0.0f }), { 0.58f * bulk, 0.56f, 0.38f * bulk }),
            preset.armorColor, { 0, 0, 0 }, 0.80f, 0.24f);
        emitPart(meshes.box,
            glm::scale(glm::translate(upperBody, { 0.0f, 1.32f, 0.14f * bulk }), { 0.42f * bulk, 0.26f, 0.12f }),
            preset.armorColor * 1.15f, { 0, 0, 0 }, 0.88f, 0.20f);
        emitPart(meshes.sphere,
            glm::scale(glm::translate(upperBody, { 0.0f, 1.32f, 0.20f * bulk }), { 0.14f, 0.14f, 0.08f }),
            preset.accentColor, preset.accentColor * 2.2f, 0.2f, 0.1f);

        // Neck + Rounded Armored Helmet + Glowing Cyber Visor
        emitPart(meshes.cylinder,
            glm::scale(glm::translate(upperBody, { 0.0f, 1.56f, 0.0f }), { 0.14f, 0.14f, 0.14f }),
            preset.suitColor, { 0, 0, 0 }, 0.4f, 0.5f);
        emitPart(meshes.sphere,
            glm::scale(glm::translate(upperBody, { 0.0f, 1.74f, 0.0f }), { 0.32f, 0.36f, 0.34f }),
            preset.armorColor * 1.1f, { 0, 0, 0 }, 0.85f, 0.22f);
        emitPart(meshes.box,
            glm::scale(glm::translate(upperBody, { 0.0f, 1.75f, 0.14f }), { 0.26f, 0.075f, 0.10f }),
            preset.accentColor, preset.accentColor * 2.4f, 0.1f, 0.1f);

        // Arm kinematics
        float swing = (state == FighterState::Move) ? std::sin(walkPhase) * 0.60f : 0.0f;
        float lShoulderX = -0.35f + swing, rShoulderX = -0.35f - swing;
        float lElbowX = -0.55f, rElbowX = -0.55f;

        if (state == FighterState::LightPunch) {
            lShoulderX = -1.55f * atkPhase;
            lElbowX = -0.05f * atkPhase;
        }
        else if (state == FighterState::HeavyPunch) {
            rShoulderX = -1.65f * atkPhase;
            rElbowX = -0.05f * atkPhase;
        }
        else if (state == FighterState::Block) {
            lShoulderX = -1.25f; lElbowX = -1.15f;
            rShoulderX = -1.25f; rElbowX = -1.15f;
        }
        else if (state == FighterState::SpecialOverdrive) {
            lShoulderX = -1.45f; rShoulderX = -1.45f;
            lElbowX = -0.1f; rElbowX = -0.1f;
        }

        auto drawArm = [&](float side, float shX, float elX) {
            glm::mat4 sh = glm::translate(upperBody, { side * 0.39f * bulk, 1.44f, 0.0f });
            // Shoulder Pauldron Sphere
            emitPart(meshes.sphere, glm::scale(sh, glm::vec3(0.23f * bulk)), preset.armorColor, preset.accentColor * 0.15f, 0.85f, 0.25f);
            sh = glm::rotate(sh, shX, { 1.0f, 0.0f, 0.0f });
            // Upper Arm
            emitPart(meshes.cylinder,
                glm::scale(glm::translate(sh, { 0.0f, -0.17f, 0.0f }), { 0.14f * bulk, 0.32f, 0.14f * bulk }),
                preset.suitColor, { 0, 0, 0 }, 0.5f, 0.45f);
            // Elbow Joint & Armored Forearm Gauntlet
            glm::mat4 el = glm::translate(sh, { 0.0f, -0.33f, 0.0f });
            emitPart(meshes.sphere, glm::scale(el, glm::vec3(0.13f * bulk)), preset.armorColor, { 0, 0, 0 }, 0.8f, 0.3f);
            el = glm::rotate(el, elX, { 1.0f, 0.0f, 0.0f });
            emitPart(meshes.cylinder,
                glm::scale(glm::translate(el, { 0.0f, -0.16f, 0.0f }), { 0.16f * bulk, 0.32f, 0.16f * bulk }),
                preset.armorColor, preset.accentColor * 0.28f, 0.85f, 0.22f);
            // Glowing Fist Knuckle
            emitPart(meshes.sphere,
                glm::scale(glm::translate(el, { 0.0f, -0.33f, 0.0f }), glm::vec3(0.15f * bulk)),
                preset.accentColor, preset.accentColor * (atkPhase > 0.2f ? 2.2f : 0.6f), 0.3f, 0.2f);
            };
        drawArm(-1.0f, lShoulderX, lElbowX);
        drawArm(1.0f, rShoulderX, rElbowX);

        // Leg kinematics (Upper thigh + Knee + Armored Shin)
        float lHipX = -swing, rHipX = swing;
        float lKneeX = std::max(0.0f, swing * 0.65f);
        float rKneeX = std::max(0.0f, -swing * 0.65f);
        if (state == FighterState::Kick) {
            rHipX = -1.55f * atkPhase;
            rKneeX = 0.08f;
        }

        auto drawLeg = [&](float side, float hipX, float kneeX) {
            glm::mat4 hip = glm::translate(root, { side * 0.16f * bulk, 0.82f, 0.0f });
            hip = glm::rotate(hip, hipX, { 1.0f, 0.0f, 0.0f });
            emitPart(meshes.cylinder,
                glm::scale(glm::translate(hip, { 0.0f, -0.20f, 0.0f }), { 0.18f * bulk, 0.40f, 0.18f * bulk }),
                preset.suitColor, { 0, 0, 0 }, 0.5f, 0.45f);
            glm::mat4 knee = glm::translate(hip, { 0.0f, -0.41f, 0.0f });
            emitPart(meshes.sphere, glm::scale(knee, glm::vec3(0.16f * bulk)), preset.armorColor, { 0, 0, 0 }, 0.85f, 0.25f);
            knee = glm::rotate(knee, kneeX, { 1.0f, 0.0f, 0.0f });
            emitPart(meshes.cylinder,
                glm::scale(glm::translate(knee, { 0.0f, -0.20f, 0.0f }), { 0.17f * bulk, 0.40f, 0.17f * bulk }),
                preset.armorColor, preset.accentColor * 0.18f, 0.85f, 0.22f);
            emitPart(meshes.box,
                glm::scale(glm::translate(knee, { 0.0f, -0.40f, 0.06f }), { 0.18f * bulk, 0.10f, 0.30f }),
                preset.armorColor * 0.8f, preset.accentColor * 0.2f, 0.8f, 0.3f);
            };
        drawLeg(-1.0f, lHipX, lKneeX);
        drawLeg(1.0f, rHipX, rKneeX);

        // Energy Shield Halo when Blocking
        if (state == FighterState::Block) {
            glm::mat4 sh = glm::translate(upperBody, { 0.0f, 1.25f, 0.55f });
            sh = glm::rotate(sh, 1.5708f, { 1.0f, 0.0f, 0.0f });
            sh = glm::scale(sh, glm::vec3(1.15f, 1.15f, 1.15f));
            emitPart(meshes.torus, sh, preset.accentColor, preset.accentColor * 2.8f, 0.1f, 0.1f);
        }

        // Expanding Shockwave Ring during Overdrive Special
        if (state == FighterState::SpecialOverdrive) {
            float radius = 0.8f + (stateTimer / std::max(0.01f, stateDuration)) * 4.8f;
            glm::mat4 ring = glm::scale(glm::translate(root, { 0.0f, 1.05f, 0.0f }), { radius, 1.2f, radius });
            emitPart(meshes.torus, ring, preset.accentColor, preset.accentColor * 3.5f, 0.1f, 0.1f);
        }
    }
};