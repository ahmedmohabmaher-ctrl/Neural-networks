#pragma once
#include "graphics/ProceduralMesh.hpp"
#include <glad/glad.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <cmath>
#include <string>
#include <vector>

struct ArenaTheme {
    std::string id;
    std::string name;
    std::string subtitle;
    int styleId; // 0=MMA Cage, 1=Jungle, 2=Streets, 3=Open Field
    glm::vec3 primaryColor;
    glm::vec3 secondaryColor;
    glm::vec3 floorDark;
    glm::vec3 floorLight;
    glm::vec3 skyTop;
    glm::vec3 skyHorizon;
    glm::vec3 groundHorizon;
    glm::vec3 fogColor;
    glm::vec3 keyLightColor;
    glm::vec3 sunDir;
    glm::vec3 sunColor;
};

inline std::vector<ArenaTheme> getArenaThemes() {
    return {
        {"mma_cage", "MMA OCTAGON", "Championship Steel Cage", 0,
         {0.92f, 0.16f, 0.22f}, {0.14f, 0.48f, 0.96f},
         {0.20f, 0.22f, 0.26f}, {0.30f, 0.32f, 0.36f},
         {0.03f, 0.04f, 0.08f}, {0.09f, 0.11f, 0.18f}, {0.03f, 0.03f, 0.05f},
         {0.06f, 0.07f, 0.12f}, {1.25f, 1.24f, 1.32f},
         {0.15f, 0.95f, 0.25f}, {1.00f, 0.96f, 0.90f}},

        {"emerald_jungle", "EMERALD JUNGLE", "Ancient Canopy Clearing", 1,
         {0.16f, 0.84f, 0.38f}, {0.96f, 0.78f, 0.22f},
         {0.08f, 0.22f, 0.08f}, {0.18f, 0.38f, 0.14f},
         {0.16f, 0.48f, 0.56f}, {0.58f, 0.82f, 0.66f}, {0.08f, 0.18f, 0.09f},
         {0.26f, 0.42f, 0.34f}, {1.28f, 1.22f, 0.98f},
         {0.55f, 0.72f, -0.42f}, {1.00f, 0.92f, 0.62f}},

        {"midnight_streets", "MIDNIGHT STREETS", "Rain-Slick Downtown Block", 2,
         {0.98f, 0.20f, 0.62f}, {0.10f, 0.86f, 1.00f},
         {0.06f, 0.065f, 0.08f}, {0.13f, 0.14f, 0.16f},
         {0.03f, 0.03f, 0.09f}, {0.16f, 0.08f, 0.24f}, {0.04f, 0.04f, 0.06f},
         {0.08f, 0.06f, 0.14f}, {0.95f, 0.88f, 1.15f},
         {-0.35f, 0.65f, -0.68f}, {0.98f, 0.85f, 0.62f}},

        {"open_field", "GOLDEN FIELD", "Sunlit Meadow & Rolling Hills", 3,
         {0.98f, 0.74f, 0.16f}, {0.26f, 0.78f, 0.98f},
         {0.16f, 0.38f, 0.11f}, {0.30f, 0.54f, 0.16f},
         {0.16f, 0.52f, 0.95f}, {0.72f, 0.88f, 0.98f}, {0.20f, 0.38f, 0.14f},
         {0.62f, 0.80f, 0.92f}, {1.38f, 1.28f, 1.06f},
         {0.58f, 0.52f, -0.62f}, {1.00f, 0.90f, 0.62f}}
    };
}

inline void drawThemedArena(GLuint arenaProg, const MeshLibrary& meshes,
    const ArenaTheme& theme, const glm::vec3& nexusColor, float t,
    float crowdExcitement = 0.25f, bool drawCrowd = true) {
    auto drawPart = [&](const Mesh& mesh, const glm::mat4& m,
        const glm::vec3& baseCol, const glm::vec3& emissive,
        float metallic, float roughness, const glm::vec3& rimCol, int matType = 0) {
            glUniformMatrix4fv(glGetUniformLocation(arenaProg, "uModel"), 1, GL_FALSE, glm::value_ptr(m));
            glUniform3fv(glGetUniformLocation(arenaProg, "uBaseColor"), 1, glm::value_ptr(baseCol));
            glUniform3fv(glGetUniformLocation(arenaProg, "uEmissive"), 1, glm::value_ptr(emissive));
            glUniform1f(glGetUniformLocation(arenaProg, "uMetallic"), metallic);
            glUniform1f(glGetUniformLocation(arenaProg, "uRoughness"), roughness);
            glUniform3fv(glGetUniformLocation(arenaProg, "uRimColor"), 1, glm::value_ptr(rimCol));
            glUniform1i(glGetUniformLocation(arenaProg, "uMaterialType"), matType);
            mesh.draw();
        };

    static const glm::vec3 shirtColors[] = {
        {0.88f, 0.16f, 0.22f}, {0.14f, 0.52f, 0.94f}, {0.96f, 0.72f, 0.12f},
        {0.18f, 0.80f, 0.42f}, {0.72f, 0.24f, 0.92f}, {0.94f, 0.42f, 0.14f},
        {0.14f, 0.82f, 0.86f}, {0.86f, 0.88f, 0.92f}
    };
    static const glm::vec3 skinTones[] = {
        {0.78f, 0.58f, 0.44f}, {0.58f, 0.38f, 0.25f},
        {0.86f, 0.68f, 0.54f}, {0.42f, 0.26f, 0.18f}
    };

    auto drawCheeringFan = [&](const glm::vec3& basePos, float facingYaw, int seed) {
        float phase = static_cast<float>(seed) * 1.37f;
        float speed = 4.5f + crowdExcitement * 7.0f + (seed % 3) * 0.7f;
        float hop = std::abs(std::sin(t * speed + phase)) * (0.08f + crowdExcitement * 0.34f);
        float wave = std::sin(t * (speed * 1.25f) + phase);

        glm::vec3 shirt = shirtColors[seed % 8];
        glm::vec3 skin = skinTones[(seed / 2) % 4];
        glm::vec3 pants = { 0.10f, 0.12f, 0.18f };

        glm::mat4 root = glm::translate(glm::mat4(1.0f), basePos + glm::vec3(0.0f, hop, 0.0f));
        root = glm::rotate(root, facingYaw, { 0.0f, 1.0f, 0.0f });

        drawPart(meshes.cylinder, glm::scale(glm::translate(root, { 0.0f, 0.40f, 0.0f }), { 0.36f, 0.80f, 0.28f }),
            pants, { 0, 0, 0 }, 0.08f, 0.85f, theme.primaryColor * 0.3f, 0);
        drawPart(meshes.taperedTorso, glm::scale(glm::translate(root, { 0.0f, 1.08f, 0.0f }), { 0.50f, 0.62f, 0.34f }),
            shirt, shirt * (0.06f + crowdExcitement * 0.14f), 0.12f, 0.65f, theme.primaryColor * 0.5f, 0);
        drawPart(meshes.sphere, glm::scale(glm::translate(root, { 0.0f, 1.56f, 0.0f }), { 0.30f, 0.33f, 0.30f }),
            skin, { 0, 0, 0 }, 0.05f, 0.65f, theme.keyLightColor * 0.3f, 0);

        float armLift = 2.15f + crowdExcitement * 0.75f;
        for (float side : {-1.0f, 1.0f}) {
            glm::mat4 arm = glm::translate(root, { side * 0.28f, 1.32f, 0.0f });
            arm = glm::rotate(arm, side * (0.28f + wave * 0.18f), { 0.0f, 0.0f, 1.0f });
            arm = glm::rotate(arm, -(armLift + side * wave * 0.32f), { 1.0f, 0.0f, 0.0f });
            drawPart(meshes.cylinder, glm::scale(glm::translate(arm, { 0.0f, -0.25f, 0.0f }), { 0.11f, 0.52f, 0.11f }),
                shirt * 0.9f, { 0, 0, 0 }, 0.1f, 0.7f, theme.primaryColor * 0.3f, 0);
        }
        };

    // 0: MMA OCTAGON CAGE + PACKED STADIUM CROWD
    if (theme.styleId == 0) {
        glm::mat4 octM = glm::rotate(glm::translate(glm::mat4(1.0f), { 0.0f, -0.45f, 0.0f }), 0.3927f, { 0, 1, 0 });
        drawPart(meshes.octagon, glm::scale(octM, { 20.2f, 0.90f, 20.2f }), theme.floorLight, { 0, 0, 0 }, 0.05f, 0.65f, theme.primaryColor, 1);

        drawPart(meshes.arenaDisc, glm::scale(glm::translate(glm::mat4(1.0f), { 0.0f, -1.25f, 0.0f }), { 52.0f, 0.7f, 52.0f }),
            { 0.05f, 0.055f, 0.075f }, { 0, 0, 0 }, 0.25f, 0.75f, { 0.1f, 0.1f, 0.15f }, 0);

        float cageR = 9.45f;
        glm::vec3 corners[8];
        for (int i = 0; i < 8; ++i) {
            float ang = i * (6.28318f / 8.0f) + 0.3927f;
            corners[i] = { std::cos(ang) * cageR, 0.0f, std::sin(ang) * cageR };

            glm::vec3 padCol = { 0.14f, 0.15f, 0.18f };
            if (i == 1 || i == 2) padCol = { 0.86f, 0.14f, 0.18f };
            if (i == 5 || i == 6) padCol = { 0.12f, 0.42f, 0.90f };

            drawPart(meshes.cylinder, glm::scale(glm::translate(glm::mat4(1.0f), corners[i] + glm::vec3(0, 1.35f, 0)), { 0.38f, 2.7f, 0.38f }),
                padCol, padCol * 0.12f, 0.25f, 0.45f, padCol, 0);
            drawPart(meshes.sphere, glm::scale(glm::translate(glm::mat4(1.0f), corners[i] + glm::vec3(0, 2.72f, 0)), { 0.42f, 0.24f, 0.42f }),
                { 0.85f, 0.87f, 0.92f }, { 0, 0, 0 }, 0.8f, 0.25f, { 1, 1, 1 }, 0);
        }

        for (int i = 0; i < 8; ++i) {
            glm::vec3 a = corners[i];
            glm::vec3 b = corners[(i + 1) % 8];
            glm::vec3 mid = (a + b) * 0.5f;
            glm::vec3 diff = b - a;
            float segLen = glm::length(diff);
            float yaw = std::atan2(diff.x, diff.z);

            bool isFrontPanel = (mid.z > 5.5f);
            float topRailY = isFrontPanel ? 0.55f : 2.55f;

            glm::mat4 railBase = glm::rotate(glm::translate(glm::mat4(1.0f), { mid.x, topRailY, mid.z }), yaw, { 0, 1, 0 });
            drawPart(meshes.box, glm::scale(railBase, { 0.20f, 0.18f, segLen }),
                { 0.10f, 0.11f, 0.14f }, { 0, 0, 0 }, 0.3f, 0.45f, theme.primaryColor, 0);

            glm::mat4 botBase = glm::rotate(glm::translate(glm::mat4(1.0f), { mid.x, 0.12f, mid.z }), yaw, { 0, 1, 0 });
            drawPart(meshes.box, glm::scale(botBase, { 0.16f, 0.24f, segLen }),
                { 0.18f, 0.19f, 0.22f }, { 0, 0, 0 }, 0.7f, 0.35f, theme.secondaryColor, 0);

            if (!isFrontPanel) {
                for (float y : {0.75f, 1.35f, 1.95f}) {
                    glm::mat4 wire = glm::rotate(glm::translate(glm::mat4(1.0f), { mid.x, y, mid.z }), yaw, { 0, 1, 0 });
                    drawPart(meshes.box, glm::scale(wire, { 0.035f, 0.035f, segLen }),
                        { 0.52f, 0.55f, 0.62f }, { 0, 0, 0 }, 0.90f, 0.25f, { 0.8f, 0.85f, 0.9f }, 0);
                }
                for (int k = 1; k <= 7; ++k) {
                    glm::vec3 rp = glm::mix(a, b, static_cast<float>(k) / 8.0f);
                    drawPart(meshes.cylinder, glm::scale(glm::translate(glm::mat4(1.0f), { rp.x, 1.32f, rp.z }), { 0.045f, 2.45f, 0.045f }),
                        { 0.46f, 0.50f, 0.58f }, { 0, 0, 0 }, 0.92f, 0.25f, { 0.75f, 0.82f, 0.92f }, 0);
                }
            }
        }

        glm::mat4 truss = glm::scale(glm::translate(glm::mat4(1.0f), { 0.0f, 9.5f, 0.0f }), { 17.0f, 1.1f, 17.0f });
        drawPart(meshes.torus, truss, { 0.18f, 0.20f, 0.25f }, { 0, 0, 0 }, 0.85f, 0.3f, { 0.7f, 0.8f, 1.0f }, 0);
        for (int i = 0; i < 8; ++i) {
            float ang = i * (6.28318f / 8.0f);
            glm::vec3 lp(std::cos(ang) * 8.4f, 9.1f, std::sin(ang) * 8.4f);
            drawPart(meshes.box, glm::scale(glm::translate(glm::mat4(1.0f), lp), { 1.4f, 0.28f, 0.7f }),
                { 1.0f, 0.98f, 0.95f }, { 2.4f, 2.35f, 2.6f }, 0.1f, 0.1f, { 1, 1, 1 }, 0);
        }

        for (int tier = 0; tier < 3; ++tier) {
            float rad = 16.5f + tier * 3.2f;
            float y = 0.2f + tier * 1.9f;
            drawPart(meshes.torus, glm::scale(glm::translate(glm::mat4(1.0f), { 0.0f, y, 0.0f }), { rad * 2.0f, 3.0f, rad * 2.0f }),
                { 0.08f, 0.09f, 0.13f }, { 0, 0, 0 }, 0.2f, 0.8f, theme.secondaryColor * 0.4f, 0);

            if (drawCrowd) {
                int fanCount = 14 + tier * 4;
                for (int f = 0; f < fanCount; ++f) {
                    float a = f * (6.28318f / fanCount) + tier * 0.22f;
                    glm::vec3 fp(std::cos(a) * rad, y + 0.55f, std::sin(a) * rad);
                    if (fp.z > 10.0f && std::abs(fp.x) < 7.0f) continue;
                    float yaw = std::atan2(-fp.x, -fp.z);
                    drawCheeringFan(fp, yaw, tier * 31 + f);
                }
            }
        }
    }
    // 1: EMERALD JUNGLE CLEARING + CHEERING SPECTATORS
    else if (theme.styleId == 1) {
        drawPart(meshes.arenaDisc, glm::scale(glm::translate(glm::mat4(1.0f), { 0.0f, -0.35f, 0.0f }), { 64.0f, 0.70f, 64.0f }),
            theme.floorDark, { 0, 0, 0 }, 0.02f, 0.82f, theme.primaryColor, 1);

        for (int i = 0; i < 16; ++i) {
            float ang = i * (6.28318f / 16.0f) + 0.15f;
            float r = 12.2f + (i % 3) * 2.5f;
            float h = 5.4f + (i % 4) * 1.15f;
            glm::vec3 tp(std::cos(ang) * r, 0.0f, std::sin(ang) * r);
            float lean = ((i % 2 == 0) ? 1.0f : -1.0f) * 0.06f;

            glm::mat4 trunk = glm::rotate(glm::translate(glm::mat4(1.0f), tp + glm::vec3(0, h * 0.45f, 0)), lean, { 0, 0, 1 });
            drawPart(meshes.cylinder, glm::scale(trunk, { 0.72f, h, 0.72f }),
                { 0.26f, 0.16f, 0.09f }, { 0, 0, 0 }, 0.04f, 0.88f, { 0.2f, 0.35f, 0.15f }, 0);

            glm::vec3 top = tp + glm::vec3(0, h * 0.88f, 0);
            drawPart(meshes.cone, glm::scale(glm::translate(glm::mat4(1.0f), top + glm::vec3(0, 0.3f, 0)), { 4.6f, 2.8f, 4.6f }),
                { 0.08f, 0.36f, 0.12f }, { 0, 0, 0 }, 0.02f, 0.72f, { 0.35f, 0.85f, 0.25f }, 0);
            drawPart(meshes.cone, glm::scale(glm::translate(glm::mat4(1.0f), top + glm::vec3(0, 1.55f, 0)), { 3.6f, 2.4f, 3.6f }),
                { 0.12f, 0.46f, 0.15f }, { 0, 0, 0 }, 0.02f, 0.70f, { 0.45f, 0.92f, 0.28f }, 0);
            drawPart(meshes.sphere, glm::scale(glm::translate(glm::mat4(1.0f), top + glm::vec3(0, 2.3f, 0)), { 2.5f, 1.6f, 2.5f }),
                { 0.18f, 0.54f, 0.18f }, { 0, 0, 0 }, 0.02f, 0.68f, { 0.55f, 0.95f, 0.32f }, 0);
        }

        for (int i = 0; i < 6; ++i) {
            float ang = i * (6.28318f / 6.0f) + 0.52f;
            glm::vec3 rp(std::cos(ang) * 11.2f, 1.4f, std::sin(ang) * 11.2f);
            glm::mat4 ruin = glm::rotate(glm::translate(glm::mat4(1.0f), rp), -ang + 0.2f, { 0, 1, 0 });
            drawPart(meshes.box, glm::scale(ruin, { 1.15f, 2.8f + (i % 2) * 1.1f, 1.15f }),
                { 0.28f, 0.34f, 0.27f }, { 0, 0, 0 }, 0.08f, 0.85f, theme.primaryColor, 2);
            glm::vec3 bp(std::cos(ang + 0.22f) * 10.6f, 0.45f, std::sin(ang + 0.22f) * 10.6f);
            drawPart(meshes.sphere, glm::scale(glm::translate(glm::mat4(1.0f), bp), { 1.8f, 1.1f, 1.5f }),
                { 0.24f, 0.30f, 0.22f }, { 0, 0, 0 }, 0.05f, 0.88f, theme.primaryColor, 0);
        }

        if (drawCrowd) {
            for (int f = 0; f < 24; ++f) {
                float a = f * (6.28318f / 24.0f) + 0.10f;
                float r = 9.5f + (f % 2) * 1.1f;
                glm::vec3 fp(std::cos(a) * r, 0.0f, std::sin(a) * r);
                if (fp.z > 6.5f && std::abs(fp.x) < 5.5f) continue;
                if (fp.z < -9.0f && std::abs(fp.x) < 2.5f) continue;
                drawCheeringFan(fp, std::atan2(-fp.x, -fp.z), 100 + f);
            }
        }

        for (int i = 0; i < 12; ++i) {
            float a = i * 0.55f + t * 0.35f;
            float r = 7.8f + std::sin(t + i) * 1.4f;
            float y = 1.4f + std::sin(t * 2.1f + i * 1.7f) * 0.75f;
            glm::vec3 fp(std::cos(a) * r, y, std::sin(a) * r);
            drawPart(meshes.sphere, glm::scale(glm::translate(glm::mat4(1.0f), fp), glm::vec3(0.11f)),
                { 0.95f, 0.98f, 0.35f }, { 2.4f, 2.5f, 0.65f }, 0.0f, 0.1f, { 1, 1, 0.5f }, 0);
        }
    }
    // 2: MIDNIGHT STREETS + SIDEWALK STREET-FIGHT CROWD
    else if (theme.styleId == 2) {
        drawPart(meshes.box, glm::scale(glm::translate(glm::mat4(1.0f), { 0.0f, -0.35f, 0.0f }), { 48.0f, 0.70f, 48.0f }),
            theme.floorDark, { 0, 0, 0 }, 0.30f, 0.32f, theme.secondaryColor, 1);

        drawPart(meshes.box, glm::scale(glm::translate(glm::mat4(1.0f), { -13.5f, 0.12f, 0.0f }), { 8.0f, 0.36f, 44.0f }),
            { 0.20f, 0.21f, 0.25f }, { 0, 0, 0 }, 0.10f, 0.78f, theme.primaryColor, 0);
        drawPart(meshes.box, glm::scale(glm::translate(glm::mat4(1.0f), { 13.5f, 0.12f, 0.0f }), { 8.0f, 0.36f, 44.0f }),
            { 0.20f, 0.21f, 0.25f }, { 0, 0, 0 }, 0.10f, 0.78f, theme.secondaryColor, 0);

        struct Bldg { float x, z, w, h, d; glm::vec3 neon; };
        std::vector<Bldg> bldgs = {
            {-15.5f, -12.0f, 6.2f, 15.0f, 7.0f, {0.98f, 0.18f, 0.62f}},
            {-15.5f,  -3.5f, 6.0f, 11.5f, 7.2f, {0.10f, 0.88f, 1.00f}},
            {-15.5f,   5.5f, 6.4f, 13.5f, 7.5f, {1.00f, 0.68f, 0.12f}},
            { 15.5f, -12.0f, 6.2f, 14.0f, 7.0f, {0.10f, 0.88f, 1.00f}},
            { 15.5f,  -3.5f, 6.0f, 16.0f, 7.2f, {0.98f, 0.18f, 0.62f}},
            { 15.5f,   5.5f, 6.4f, 12.0f, 7.5f, {0.58f, 0.25f, 1.00f}},
            { -6.5f, -17.5f, 7.5f, 18.0f, 6.5f, {0.10f, 0.88f, 1.00f}},
            {  6.5f, -17.5f, 7.5f, 16.5f, 6.5f, {0.98f, 0.18f, 0.62f}}
        };
        for (size_t i = 0; i < bldgs.size(); ++i) {
            const auto& b = bldgs[i];
            drawPart(meshes.box, glm::scale(glm::translate(glm::mat4(1.0f), { b.x, b.h * 0.5f, b.z }), { b.w, b.h, b.d }),
                { 0.10f, 0.10f, 0.15f }, { 0, 0, 0 }, 0.25f, 0.65f, b.neon, 2);
            float signX = (b.x < -10.0f) ? (b.x + b.w * 0.52f) : (b.x > 10.0f ? (b.x - b.w * 0.52f) : b.x);
            float signZ = (b.z < -14.0f) ? (b.z + b.d * 0.52f) : b.z;
            glm::vec3 sScale = (b.z < -14.0f) ? glm::vec3(4.2f, 0.75f, 0.22f) : glm::vec3(0.22f, 0.85f, 3.8f);
            float flicker = 0.88f + 0.12f * std::sin(t * 7.0f + static_cast<float>(i) * 2.1f);
            drawPart(meshes.box, glm::scale(glm::translate(glm::mat4(1.0f), { signX, 3.6f, signZ }), sScale),
                b.neon, b.neon * (2.3f * flicker), 0.1f, 0.1f, b.neon, 0);
        }

        for (int side : {-1, 1}) {
            for (float z : {-8.5f, 0.0f, 8.5f}) {
                float x = side * 10.2f;
                drawPart(meshes.cylinder, glm::scale(glm::translate(glm::mat4(1.0f), { x, 3.2f, z }), { 0.20f, 6.4f, 0.20f }),
                    { 0.16f, 0.18f, 0.22f }, { 0, 0, 0 }, 0.85f, 0.30f, theme.secondaryColor, 0);
                drawPart(meshes.box, glm::scale(glm::translate(glm::mat4(1.0f), { x - side * 0.85f, 6.3f, z }), { 1.7f, 0.14f, 0.16f }),
                    { 0.16f, 0.18f, 0.22f }, { 0, 0, 0 }, 0.85f, 0.3f, theme.secondaryColor, 0);
                drawPart(meshes.sphere, glm::scale(glm::translate(glm::mat4(1.0f), { x - side * 1.55f, 6.12f, z }), { 0.42f, 0.24f, 0.42f }),
                    { 1.0f, 0.90f, 0.65f }, { 2.8f, 2.2f, 1.2f }, 0.1f, 0.1f, { 1.0f, 0.85f, 0.5f }, 0);
            }
        }

        for (float x : {-5.5f, -1.8f, 1.8f, 5.5f}) {
            drawPart(meshes.box, glm::scale(glm::translate(glm::mat4(1.0f), { x, 0.52f, -10.8f }), { 2.6f, 0.95f, 0.42f }),
                { 0.85f, 0.22f, 0.16f }, { 0.35f, 0.06f, 0.04f }, 0.25f, 0.5f, { 1, 0.5f, 0.2f }, 0);
        }

        if (drawCrowd) {
            int idx = 0;
            for (int side : {-1, 1}) {
                for (int k = 0; k < 10; ++k) {
                    float z = -8.5f + k * 1.85f;
                    float x = side * (10.5f + (k % 2) * 1.05f);
                    drawCheeringFan({ x, 0.30f, z }, side < 0 ? 1.57f : -1.57f, 200 + idx++);
                }
            }
            for (float x : {-6.5f, -4.6f, -2.8f, 2.8f, 4.6f, 6.5f}) {
                drawCheeringFan({ x, 0.0f, -12.0f }, 0.0f, 240 + idx++);
            }
        }
    }
    // 3: GOLDEN OPEN FIELD + FENCE-LINE CROWD
    else {
        drawPart(meshes.arenaDisc, glm::scale(glm::translate(glm::mat4(1.0f), { 0.0f, -0.35f, 0.0f }), { 92.0f, 0.70f, 92.0f }),
            theme.floorDark, { 0, 0, 0 }, 0.02f, 0.82f, theme.primaryColor, 1);

        for (int i = 0; i < 12; ++i) {
            float ang = i * (6.28318f / 12.0f) + 0.18f;
            float dist = 36.0f + (i % 3) * 5.0f;
            float hillH = 8.5f + (i % 4) * 2.8f;
            glm::vec3 hp(std::cos(ang) * dist, -1.6f, std::sin(ang) * dist);
            drawPart(meshes.sphere, glm::scale(glm::translate(glm::mat4(1.0f), hp), { 24.0f, hillH * 2.0f, 22.0f }),
                { 0.18f + (i % 2) * 0.05f, 0.42f + (i % 3) * 0.04f, 0.14f }, { 0, 0, 0 }, 0.02f, 0.88f, theme.primaryColor * 0.5f, 0);
        }

        int posts = 18;
        float fenceR = 11.4f;
        for (int i = 0; i < posts; ++i) {
            float a1 = i * (6.28318f / posts);
            float a2 = (i + 1) * (6.28318f / posts);
            glm::vec3 p1(std::cos(a1) * fenceR, 0.0f, std::sin(a1) * fenceR);
            glm::vec3 p2(std::cos(a2) * fenceR, 0.0f, std::sin(a2) * fenceR);
            if (p1.z > 8.5f && p2.z > 8.5f) continue;

            drawPart(meshes.box, glm::scale(glm::translate(glm::mat4(1.0f), p1 + glm::vec3(0, 0.72f, 0)), { 0.22f, 1.45f, 0.22f }),
                { 0.42f, 0.27f, 0.14f }, { 0, 0, 0 }, 0.05f, 0.86f, theme.primaryColor, 0);

            glm::vec3 mid = (p1 + p2) * 0.5f;
            glm::vec3 diff = p2 - p1;
            float len = glm::length(diff);
            float yaw = std::atan2(diff.x, diff.z);
            for (float y : {0.50f, 1.05f}) {
                glm::mat4 rail = glm::rotate(glm::translate(glm::mat4(1.0f), { mid.x, y, mid.z }), yaw, { 0, 1, 0 });
                drawPart(meshes.box, glm::scale(rail, { 0.10f, 0.14f, len }),
                    { 0.48f, 0.31f, 0.16f }, { 0, 0, 0 }, 0.05f, 0.86f, theme.primaryColor, 0);
            }
        }

        for (int i = 0; i < 8; ++i) {
            float ang = i * (6.28318f / 8.0f) + 0.45f;
            if (std::sin(ang) > 0.65f) continue;
            glm::vec3 tp(std::cos(ang) * 16.5f, 0.0f, std::sin(ang) * 16.5f);
            drawPart(meshes.cylinder, glm::scale(glm::translate(glm::mat4(1.0f), tp + glm::vec3(0, 2.2f, 0)), { 0.65f, 4.4f, 0.65f }),
                { 0.34f, 0.22f, 0.12f }, { 0, 0, 0 }, 0.04f, 0.88f, theme.primaryColor, 0);
            drawPart(meshes.sphere, glm::scale(glm::translate(glm::mat4(1.0f), tp + glm::vec3(0, 4.6f, 0)), { 4.2f, 3.3f, 4.2f }),
                { 0.18f, 0.50f, 0.15f }, { 0, 0, 0 }, 0.02f, 0.78f, theme.primaryColor, 0);
            drawPart(meshes.sphere, glm::scale(glm::translate(glm::mat4(1.0f), tp + glm::vec3(1.1f, 4.0f, 0.6f)), { 2.8f, 2.4f, 2.8f }),
                { 0.24f, 0.58f, 0.18f }, { 0, 0, 0 }, 0.02f, 0.78f, theme.primaryColor, 0);
        }

        if (drawCrowd) {
            for (int f = 0; f < 28; ++f) {
                float a = f * (6.28318f / 28.0f);
                float r = 12.6f + (f % 2) * 0.9f;
                glm::vec3 fp(std::cos(a) * r, 0.0f, std::sin(a) * r);
                if (fp.z > 7.5f && std::abs(fp.x) < 7.0f) continue;
                if (fp.z < -10.0f && std::abs(fp.x) < 2.8f) continue;
                drawCheeringFan(fp, std::atan2(-fp.x, -fp.z), 300 + f);
            }
        }
    }

    glm::mat4 pedRing = glm::scale(glm::translate(glm::mat4(1.0f), { 0.0f, 0.14f, -10.8f }), { 3.2f, 0.7f, 3.2f });
    drawPart(meshes.torus, pedRing, nexusColor, nexusColor * 1.85f, 0.2f, 0.1f, nexusColor, 0);
}