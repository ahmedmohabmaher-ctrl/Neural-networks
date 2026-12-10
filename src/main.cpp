#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>

#define STB_IMAGE_IMPLEMENTATION
#include "audio/SoundEngine.hpp"
#include "audio/VoiceSystem.hpp"
#include "combat/AdaptiveCombatAI.hpp"
#include "combat/Fighter.hpp"
#include "graphics/ArenaThemes.hpp"
#include "graphics/ProceduralMesh.hpp"
#include "graphics/SkinnedModel.hpp"
#include "nexus/NexusAI.hpp"
#include "ui/ArabicText.hpp"

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

enum class GameScreen {
    Title,
    ModeSelect,
    CharacterSelect,
    Arena
};

enum class GameMode {
    FreeMode,
    LevelMode
};

enum class PowerUpType {
    Health,
    Energy,
    Fury
};

enum class SignatureKind {
    NeuralBlitz,   // KAI-09
    SeismicQuake,  // TITAN-X
    PhantomBlink,  // SPECTRE
    AegisNova      // VALKYRIE
};

enum class MoveVariant {
    None,
    Jab1,
    Cross2,
    SpinningBackfist3, // 3-hit J -> J -> J chain finisher
    HeavyHook,
    UppercutLauncher,  // Move held + K
    LowKick,
    RoundhouseKick,    // Move held + L
    SpinningElbow,     // I
    SweepTakedown,     // O
    SignatureOverdrive
};

struct SignatureInfo {
    SignatureKind kind;
    std::string name;
    std::string shortDesc;
    glm::vec3 color;
};

struct ArenaPowerUp {
    bool active = false;
    PowerUpType type = PowerUpType::Energy;
    glm::vec3 pos{ 0.0f };
    float lifetime = 0.0f;
};

struct ShockwaveVfx {
    glm::vec3 pos{ 0.0f };
    glm::vec3 color{ 1.0f };
    float radius = 0.5f;
    float maxRadius = 5.0f;
    float life = 0.5f;
    float maxLife = 0.5f;
    float yHeight = 0.25f;
    float thickness = 0.6f;
};

struct ChatEntry {
    std::string sender;
    std::string text;
    bool isNexus;
};

struct FloatingPopup {
    glm::vec3 worldPos;
    std::string text;
    ImVec4 color;
    float life;
    float maxLife;
    float scale;
};

struct QuickChatOption {
    std::string label;
    std::string message;
    glm::vec3 colA;
    glm::vec3 colB;
};

struct HdrPipeline {
    GLuint msaaFbo = 0, msaaColorTex = 0, msaaDepthRbo = 0;
    GLuint hdrFbo = 0, hdrColorTex = 0;
    int width = 0, height = 0;
    int samples = 4;

    void ensureSize(int w, int h) {
        if (w <= 0 || h <= 0) return;
        if (w == width && h == height && msaaFbo != 0) return;
        destroy();
        width = w;
        height = h;

        glGenFramebuffers(1, &msaaFbo);
        glBindFramebuffer(GL_FRAMEBUFFER, msaaFbo);

        glGenTextures(1, &msaaColorTex);
        glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, msaaColorTex);
        glTexImage2DMultisample(GL_TEXTURE_2D_MULTISAMPLE, samples, GL_RGBA16F, w, h, GL_TRUE);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D_MULTISAMPLE, msaaColorTex, 0);

        glGenRenderbuffers(1, &msaaDepthRbo);
        glBindRenderbuffer(GL_RENDERBUFFER, msaaDepthRbo);
        glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_DEPTH24_STENCIL8, w, h);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, msaaDepthRbo);

        glGenFramebuffers(1, &hdrFbo);
        glBindFramebuffer(GL_FRAMEBUFFER, hdrFbo);

        glGenTextures(1, &hdrColorTex);
        glBindTexture(GL_TEXTURE_2D, hdrColorTex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, w, h, 0, GL_RGBA, GL_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, hdrColorTex, 0);

        glBindFramebuffer(GL_FRAMEBUFFER, 0);
    }

    void destroy() {
        if (msaaFbo)      glDeleteFramebuffers(1, &msaaFbo);
        if (msaaColorTex) glDeleteTextures(1, &msaaColorTex);
        if (msaaDepthRbo) glDeleteRenderbuffers(1, &msaaDepthRbo);
        if (hdrFbo)       glDeleteFramebuffers(1, &hdrFbo);
        if (hdrColorTex)  glDeleteTextures(1, &hdrColorTex);
        msaaFbo = msaaColorTex = msaaDepthRbo = hdrFbo = hdrColorTex = 0;
    }
};

struct ShadowMap {
    static constexpr int SIZE = 2048;
    GLuint fbo = 0;
    GLuint depthTex = 0;

    void init() {
        glGenFramebuffers(1, &fbo);
        glGenTextures(1, &depthTex);
        glBindTexture(GL_TEXTURE_2D, depthTex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, SIZE, SIZE, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
        float border[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
        glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, border);

        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, depthTex, 0);
        glDrawBuffer(GL_NONE);
        glReadBuffer(GL_NONE);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
    }

    void destroy() {
        if (fbo)      glDeleteFramebuffers(1, &fbo);
        if (depthTex) glDeleteTextures(1, &depthTex);
        fbo = depthTex = 0;
    }
};

static std::string readTextFile(const std::string& path) {
    std::ifstream f(path);
    if (!f.is_open()) {
        std::cerr << "[Shader] Failed to open: " << path << "\n";
        return "";
    }
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

static GLuint compileShader(GLenum type, const std::string& path) {
    std::string src = readTextFile(path);
    GLuint s = glCreateShader(type);
    const char* cstr = src.c_str();
    glShaderSource(s, 1, &cstr, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetShaderInfoLog(s, sizeof(log), nullptr, log);
        std::cerr << "[Shader Compile Error] " << path << ":\n" << log << "\n";
    }
    return s;
}

static GLuint buildProgram(const std::string& vPath, const std::string& fPath) {
    GLuint v = compileShader(GL_VERTEX_SHADER, vPath);
    GLuint f = compileShader(GL_FRAGMENT_SHADER, fPath);
    GLuint p = glCreateProgram();
    glAttachShader(p, v);
    glAttachShader(p, f);
    glLinkProgram(p);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetProgramInfoLog(p, sizeof(log), nullptr, log);
        std::cerr << "[Shader Link Error] " << vPath << " + " << fPath << ":\n" << log << "\n";
    }
    glDeleteShader(v);
    glDeleteShader(f);
    return p;
}

static void applyVibrantTheme() {
    ImGuiStyle& st = ImGui::GetStyle();
    st.WindowRounding = 12.0f;
    st.ChildRounding = 8.0f;
    st.FrameRounding = 6.0f;
    st.GrabRounding = 6.0f;
    st.WindowBorderSize = 1.2f;
    st.FrameBorderSize = 1.0f;
    st.WindowPadding = ImVec2(12, 10);
    st.ItemSpacing = ImVec2(8, 6);

    ImVec4* c = st.Colors;
    c[ImGuiCol_WindowBg] = ImVec4(0.04f, 0.045f, 0.11f, 0.86f);
    c[ImGuiCol_ChildBg] = ImVec4(0.03f, 0.035f, 0.09f, 0.80f);
    c[ImGuiCol_Border] = ImVec4(0.24f, 0.72f, 1.00f, 0.55f);
    c[ImGuiCol_TitleBg] = ImVec4(0.07f, 0.08f, 0.22f, 0.96f);
    c[ImGuiCol_TitleBgActive] = ImVec4(0.12f, 0.18f, 0.44f, 0.98f);
    c[ImGuiCol_Button] = ImVec4(0.14f, 0.34f, 0.62f, 0.90f);
    c[ImGuiCol_ButtonHovered] = ImVec4(0.22f, 0.54f, 0.88f, 0.98f);
    c[ImGuiCol_ButtonActive] = ImVec4(0.30f, 0.74f, 1.00f, 1.00f);
    c[ImGuiCol_FrameBg] = ImVec4(0.08f, 0.10f, 0.22f, 0.90f);
    c[ImGuiCol_PlotHistogram] = ImVec4(0.18f, 0.90f, 1.00f, 1.00f);
}

static ImU32 toCol32(const glm::vec3& c, float a = 1.0f) {
    return ImGui::ColorConvertFloat4ToU32(ImVec4(
        std::clamp(c.r, 0.0f, 1.0f),
        std::clamp(c.g, 0.0f, 1.0f),
        std::clamp(c.b, 0.0f, 1.0f),
        std::clamp(a, 0.0f, 1.0f)));
}

static float rotateTowardsAngle(float current, float target, float maxStep) {
    constexpr float PI_F = 3.14159265359f;
    float diff = std::fmod(target - current + PI_F, 2.0f * PI_F);
    if (diff < 0.0f) diff += 2.0f * PI_F;
    diff -= PI_F;
    if (std::abs(diff) <= maxStep) return target;
    return current + (diff > 0.0f ? maxStep : -maxStep);
}

static SignatureInfo getFighterSignature(const std::string& presetName) {
    std::string lower = presetName;
    std::transform(lower.begin(), lower.end(), lower.begin(),
        [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

    if (lower.find("titan") != std::string::npos) {
        return { SignatureKind::SeismicQuake, "SEISMIC QUAKE",
                "360° Shockwave + Instant Guard Break & Launch", {1.00f, 0.62f, 0.10f} };
    }
    if (lower.find("spectre") != std::string::npos) {
        return { SignatureKind::PhantomBlink, "PHANTOM BLINK",
                "Teleport Behind Enemy + Unblockable Backstab", {0.86f, 0.18f, 1.00f} };
    }
    if (lower.find("valkyrie") != std::string::npos) {
        return { SignatureKind::AegisNova, "AEGIS NOVA",
                "+70 HP Surge + Nova Knockback + 6s Shield Armor", {0.08f, 0.96f, 0.58f} };
    }
    return { SignatureKind::NeuralBlitz, "NEURAL BLITZ",
            "Lightning Dash Strike + Full Stamina + 5s Overclock", {0.06f, 0.92f, 1.00f} };
}

static glm::vec3 powerUpColor(PowerUpType t) {
    switch (t) {
    case PowerUpType::Health: return { 0.10f, 0.96f, 0.45f };
    case PowerUpType::Energy: return { 0.06f, 0.88f, 1.00f };
    case PowerUpType::Fury:   return { 1.00f, 0.68f, 0.08f };
    }
    return { 1.0f, 1.0f, 1.0f };
}

static std::string powerUpLabel(PowerUpType t) {
    switch (t) {
    case PowerUpType::Health: return "+55 HP";
    case PowerUpType::Energy: return "+50 ENERGY";
    case PowerUpType::Fury:   return "FURY +35% DMG";
    }
    return "ORB";
}

static bool isAttackState(FighterState st) {
    return st == FighterState::LightPunch || st == FighterState::HeavyPunch ||
        st == FighterState::Kick || st == FighterState::SpecialOverdrive;
}

static void drawTextScaled(ImDrawList* dl, float scale, const ImVec2& pos, ImU32 col, const std::string& text, bool shadow = true) {
    ImFont* font = ImGui::GetFont();
    float sz = ImGui::GetFontSize() * scale;
    if (shadow) {
        dl->AddText(font, sz, ImVec2(pos.x + 2.0f, pos.y + 2.0f), IM_COL32(0, 0, 0, 210), text.c_str());
    }
    dl->AddText(font, sz, pos, col, text.c_str());
}

static ImVec2 calcTextScaled(float scale, const std::string& text) {
    ImFont* font = ImGui::GetFont();
    return font->CalcTextSizeA(ImGui::GetFontSize() * scale, FLT_MAX, 0.0f, text.c_str());
}

static void drawSlantedPanel(ImDrawList* dl, const ImVec2& p0, const ImVec2& p1, float skew,
    const glm::vec3& colA, const glm::vec3& colB,
    float bgAlpha = 0.88f, float borderThick = 2.0f, bool brightBorder = false) {
    ImVec2 tl(p0.x + skew, p0.y);
    ImVec2 tr(p1.x + skew, p0.y);
    ImVec2 br(p1.x - skew, p1.y);
    ImVec2 bl(p0.x - skew, p1.y);

    dl->AddQuadFilled(tl, tr, br, bl, toCol32(glm::mix(glm::vec3(0.03f, 0.04f, 0.09f), colA, 0.18f), bgAlpha));

    ImVec2 midR = ImVec2(br.x + (tr.x - br.x) * 0.45f, p0.y + (p1.y - p0.y) * 0.55f);
    ImVec2 midL = ImVec2(bl.x + (tl.x - bl.x) * 0.45f, p0.y + (p1.y - p0.y) * 0.55f);
    dl->AddQuadFilled(tl, tr, midR, midL, toCol32(glm::mix(colA, colB, 0.35f), 0.24f));

    float w = p1.x - p0.x;
    ImVec2 sTL(tl.x + w * 0.62f, tl.y);
    ImVec2 sTR(tl.x + w * 0.78f, tl.y);
    ImVec2 sBR(bl.x + w * 0.72f, bl.y);
    ImVec2 sBL(bl.x + w * 0.56f, bl.y);
    dl->AddQuadFilled(sTL, sTR, sBR, sBL, toCol32(colB, 0.14f));

    ImVec2 barBR(tr.x - skew * 0.12f, p0.y + 4.0f);
    ImVec2 barBL(tl.x - skew * 0.12f, p0.y + 4.0f);
    dl->AddQuadFilled(tl, tr, barBR, barBL, toCol32(colA, 0.96f));

    ImU32 bCol = brightBorder ? IM_COL32(255, 255, 255, 240) : toCol32(colA, 0.80f);
    dl->AddQuad(tl, tr, br, bl, bCol, borderThick);
}

static void drawSegmentedBar(ImDrawList* dl, const ImVec2& pos, float width, float height,
    float frac, const glm::vec3& colA, const glm::vec3& colB,
    int segments = 16, bool rightAligned = false, float skew = 4.0f) {
    frac = std::clamp(frac, 0.0f, 1.0f);
    float gap = 3.0f;
    float segW = (width - gap * (segments - 1)) / static_cast<float>(segments);

    for (int i = 0; i < segments; ++i) {
        int idx = rightAligned ? (segments - 1 - i) : i;
        float segStart = static_cast<float>(idx) / static_cast<float>(segments);
        float segEnd = static_cast<float>(idx + 1) / static_cast<float>(segments);
        float fill = std::clamp((frac - segStart) / std::max(0.0001f, segEnd - segStart), 0.0f, 1.0f);

        float x0 = pos.x + i * (segW + gap);
        float x1 = x0 + segW;
        ImVec2 tl(x0 + skew, pos.y);
        ImVec2 tr(x1 + skew, pos.y);
        ImVec2 br(x1 - skew, pos.y + height);
        ImVec2 bl(x0 - skew, pos.y + height);

        dl->AddQuadFilled(tl, tr, br, bl, IM_COL32(18, 22, 38, 190));

        if (fill > 0.01f) {
            float tGrad = static_cast<float>(idx) / static_cast<float>(std::max(1, segments - 1));
            glm::vec3 c = glm::mix(colA, colB, tGrad);
            dl->AddQuadFilled(tl, tr, br, bl, toCol32(c, 0.95f * fill + 0.05f));
            dl->AddLine(tl, tr, IM_COL32(255, 255, 255, static_cast<int>(130 * fill)), 1.2f);
        }
    }
}

static void drawRoundOrbs(ImDrawList* dl, const ImVec2& startPos, int wins, int needed,
    const glm::vec3& col, bool rightToLeft) {
    for (int i = 0; i < needed; ++i) {
        float cx = rightToLeft ? (startPos.x - i * 20.0f) : (startPos.x + i * 20.0f);
        float cy = startPos.y;
        bool lit = (i < wins);
        dl->AddCircleFilled(ImVec2(cx, cy), 6.5f, lit ? toCol32(col, 1.0f) : IM_COL32(20, 24, 40, 220));
        if (lit) {
            dl->AddCircle(ImVec2(cx, cy), 9.0f, toCol32(col, 0.45f), 16, 2.0f);
        }
        dl->AddCircle(ImVec2(cx, cy), 6.5f, lit ? IM_COL32(255, 255, 255, 240) : toCol32(col, 0.55f), 16, 1.5f);
    }
}

static bool drawSlantedCardButton(const char* id, const ImVec2& p0, const ImVec2& size, float skew,
    const std::string& title, const std::string& subtitle, const std::string& badge,
    const glm::vec3& colA, const glm::vec3& colB,
    bool selected, bool centeredText = false, float titleScale = 1.05f,
    bool disabled = false) {
    ImGui::SetCursorScreenPos(p0);
    bool clicked = ImGui::InvisibleButton(id, size);
    bool hovered = !disabled && ImGui::IsItemHovered();
    if (disabled) clicked = false;

    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p1(p0.x + size.x, p0.y + size.y);

    float lift = disabled ? 0.0f : (selected ? -2.0f : (hovered ? -1.5f : 0.0f));
    ImVec2 q0(p0.x, p0.y + lift);
    ImVec2 q1(p1.x, p1.y + lift);

    ImVec2 tl(q0.x + skew, q0.y);
    ImVec2 tr(q1.x + skew, q0.y);
    ImVec2 br(q1.x - skew, q1.y);
    ImVec2 bl(q0.x - skew, q1.y);

    if (selected && !disabled) {
        ImVec2 gTL(tl.x - 3, tl.y - 3), gTR(tr.x + 3, tr.y - 3), gBR(br.x + 3, br.y + 3), gBL(bl.x - 3, bl.y + 3);
        dl->AddQuad(gTL, gTR, gBR, gBL, toCol32(colA, 0.55f), 5.0f);
    }

    float boost = disabled ? 0.22f : (selected ? 0.95f : (hovered ? 0.78f : 0.52f));
    dl->AddQuadFilled(tl, tr, br, bl, toCol32(glm::mix(glm::vec3(0.05f, 0.06f, 0.13f), colB, 0.34f * boost),
        disabled ? 0.72f : (selected ? 0.96f : 0.88f)));

    float bandFrac = disabled ? 0.16f : (selected ? 0.58f : (hovered ? 0.44f : 0.30f));
    ImVec2 bTR(tl.x + size.x * bandFrac, tl.y);
    ImVec2 bBR(bl.x + size.x * (bandFrac - 0.08f), bl.y);
    dl->AddQuadFilled(tl, bTR, bBR, bl, toCol32(colA, disabled ? 0.14f : (selected ? 0.62f : (hovered ? 0.44f : 0.28f))));

    dl->AddQuadFilled(tl, tr, ImVec2(tr.x - skew * 0.1f, q0.y + 4.5f), ImVec2(tl.x - skew * 0.1f, q0.y + 4.5f),
        toCol32(glm::min(colA + glm::vec3(0.25f), glm::vec3(1.0f)),
            disabled ? 0.28f : (selected ? 1.0f : 0.80f)));

    ImU32 borderCol = disabled ? toCol32(colA, 0.26f)
        : (selected ? IM_COL32(255, 255, 255, 245)
            : (hovered ? toCol32(glm::min(colA + glm::vec3(0.3f), glm::vec3(1.0f)), 0.95f)
                : toCol32(colA, 0.62f)));
    dl->AddQuad(tl, tr, br, bl, borderCol, selected && !disabled ? 2.6f : (hovered ? 2.0f : 1.3f));

    dl->PushClipRect(ImVec2(q0.x + std::abs(skew) * 0.35f, q0.y + 2.0f),
        ImVec2(q1.x - std::abs(skew) * 0.35f, q1.y - 2.0f), true);

    float padX = std::abs(skew) + 12.0f;
    ImVec2 tSz = calcTextScaled(titleScale, title);
    ImU32 titleCol = disabled ? IM_COL32(150, 160, 185, 180) : IM_COL32(255, 255, 255, 255);

    if (subtitle.empty() && badge.empty()) {
        float tx = centeredText ? (q0.x + (size.x - tSz.x) * 0.5f) : (q0.x + padX);
        float ty = q0.y + (size.y - tSz.y) * 0.5f + 1.0f;
        drawTextScaled(dl, titleScale, { tx, ty }, titleCol, title);
    }
    else {
        float tx = centeredText ? (q0.x + (size.x - tSz.x) * 0.5f) : (q0.x + padX);
        drawTextScaled(dl, titleScale, { tx, q0.y + 9.0f }, titleCol, title);
        if (!subtitle.empty()) {
            ImVec2 sSz = calcTextScaled(0.84f, subtitle);
            float sx = centeredText ? (q0.x + (size.x - sSz.x) * 0.5f) : (q0.x + padX);
            drawTextScaled(dl, 0.84f, { sx, q0.y + 11.0f + tSz.y },
                disabled ? IM_COL32(140, 150, 175, 165) : IM_COL32(220, 232, 250, 235), subtitle);
        }
        if (!badge.empty()) {
            ImVec2 bSz = calcTextScaled(0.78f, badge);
            ImVec2 bp0(q0.x + padX, q1.y - bSz.y - 9.0f);
            ImVec2 bp1(bp0.x + bSz.x + 12.0f, q1.y - 5.0f);
            dl->AddRectFilled(bp0, bp1, IM_COL32(8, 10, 24, 210), 4.0f);
            dl->AddRect(bp0, bp1, toCol32(colA, disabled ? 0.35f : 0.90f), 4.0f, 0, 1.0f);
            drawTextScaled(dl, 0.78f, { bp0.x + 6.0f, bp0.y + 1.5f }, titleCol, badge, false);
        }
    }

    dl->PopClipRect();
    return clicked;
}

static void drawVsEmblem(ImDrawList* dl, const ImVec2& center, float t,
    const glm::vec3& leftCol, const glm::vec3& rightCol) {
    float pulse = 0.5f + 0.5f * std::sin(t * 4.2f);
    float rOuter = 44.0f + pulse * 4.0f;
    float rInner = 34.0f;

    dl->AddRectFilledMultiColor(ImVec2(center.x - 160, center.y - 3), ImVec2(center.x, center.y + 3),
        toCol32(leftCol, 0.0f), toCol32(leftCol, 0.85f),
        toCol32(leftCol, 0.85f), toCol32(leftCol, 0.0f));
    dl->AddRectFilledMultiColor(ImVec2(center.x, center.y - 3), ImVec2(center.x + 160, center.y + 3),
        toCol32(rightCol, 0.85f), toCol32(rightCol, 0.0f),
        toCol32(rightCol, 0.0f), toCol32(rightCol, 0.85f));

    ImVec2 hPts[4] = {
        {center.x, center.y - rOuter},
        {center.x + rOuter, center.y},
        {center.x, center.y + rOuter},
        {center.x - rOuter, center.y}
    };
    dl->AddConvexPolyFilled(hPts, 4, IM_COL32(255, 210, 40, static_cast<int>(55 + 45 * pulse)));

    ImVec2 top(center.x, center.y - rInner);
    ImVec2 right(center.x + rInner, center.y);
    ImVec2 bot(center.x, center.y + rInner);
    ImVec2 left(center.x - rInner, center.y);

    dl->AddTriangleFilled(top, bot, left, toCol32(leftCol * 0.75f, 0.96f));
    dl->AddTriangleFilled(top, right, bot, toCol32(rightCol * 0.75f, 0.96f));
    dl->AddPolyline(hPts, 4, IM_COL32(255, 235, 130, 240), ImDrawFlags_Closed, 2.5f);

    ImVec2 cPts[4] = {
        {center.x, center.y - 25.0f},
        {center.x + 25.0f, center.y},
        {center.x, center.y + 25.0f},
        {center.x - 25.0f, center.y}
    };
    dl->AddConvexPolyFilled(cPts, 4, IM_COL32(10, 12, 24, 235));
    dl->AddPolyline(cPts, 4, IM_COL32(255, 255, 255, 235), ImDrawFlags_Closed, 1.8f);

    ImVec2 vsSz = calcTextScaled(1.65f, "VS");
    drawTextScaled(dl, 1.65f, { center.x - vsSz.x * 0.5f - 1.0f, center.y - vsSz.y * 0.5f },
        IM_COL32(255, 224, 70, 255), "VS");
}

static bool drawModeShowcaseCard(const char* id, const ImVec2& p0, const ImVec2& size, float skew,
    const std::string& tag, const std::string& title, const std::string& subtitle,
    const std::vector<std::string>& bullets, const std::string& footerCta,
    const glm::vec3& colA, const glm::vec3& colB, bool highlighted) {
    ImGui::SetCursorScreenPos(p0);
    bool clicked = ImGui::InvisibleButton(id, size);
    bool hovered = ImGui::IsItemHovered();
    bool active = highlighted || hovered;

    ImDrawList* dl = ImGui::GetWindowDrawList();
    float lift = active ? -5.0f : 0.0f;
    ImVec2 q0(p0.x, p0.y + lift);
    ImVec2 q1(p0.x + size.x, p0.y + size.y + lift);

    ImVec2 tl(q0.x + skew, q0.y);
    ImVec2 tr(q1.x + skew, q0.y);
    ImVec2 br(q1.x - skew, q1.y);
    ImVec2 bl(q0.x - skew, q1.y);

    if (active) {
        ImVec2 gTL(tl.x - 5, tl.y - 5), gTR(tr.x + 5, tr.y - 5), gBR(br.x + 5, br.y + 5), gBL(bl.x - 5, bl.y + 5);
        dl->AddQuad(gTL, gTR, gBR, gBL, toCol32(colA, 0.50f), 6.0f);
    }

    drawSlantedPanel(dl, q0, q1, skew, colA, colB, active ? 0.92f : 0.80f, active ? 3.0f : 1.6f, active);

    float padX = std::abs(skew) + 28.0f;
    ImVec2 tagSz = calcTextScaled(0.84f, tag);
    ImVec2 tp0(q0.x + padX, q0.y + 22.0f);
    ImVec2 tp1(tp0.x + tagSz.x + 18.0f, tp0.y + tagSz.y + 8.0f);
    dl->AddRectFilled(tp0, tp1, toCol32(colA, 0.26f), 6.0f);
    dl->AddRect(tp0, tp1, toCol32(colA, 0.95f), 6.0f, 0, 1.4f);
    drawTextScaled(dl, 0.84f, { tp0.x + 9.0f, tp0.y + 4.0f }, IM_COL32(255, 255, 255, 255), tag, false);

    drawTextScaled(dl, 2.05f, { q0.x + padX, q0.y + 62.0f }, IM_COL32(255, 255, 255, 255), title);
    drawTextScaled(dl, 0.98f, { q0.x + padX, q0.y + 108.0f }, toCol32(glm::min(colA + glm::vec3(0.30f), glm::vec3(1.0f)), 1.0f), subtitle);

    dl->AddLine(ImVec2(q0.x + padX, q0.y + 140.0f), ImVec2(q1.x - padX, q0.y + 140.0f), toCol32(colA, 0.45f), 1.5f);

    float by = q0.y + 158.0f;
    for (const auto& b : bullets) {
        dl->AddCircleFilled(ImVec2(q0.x + padX + 5.0f, by + 9.0f), 4.0f, toCol32(colA, 0.95f));
        drawTextScaled(dl, 0.92f, { q0.x + padX + 18.0f, by }, IM_COL32(232, 240, 255, 240), b);
        by += 30.0f;
    }

    ImVec2 ctaP0(q0.x + padX - 4.0f, q1.y - 62.0f);
    ImVec2 ctaP1(q1.x - padX + 4.0f, q1.y - 18.0f);
    ImVec2 cTL(ctaP0.x + 8, ctaP0.y), cTR(ctaP1.x + 8, ctaP0.y), cBR(ctaP1.x - 8, ctaP1.y), cBL(ctaP0.x - 8, ctaP1.y);
    dl->AddQuadFilled(cTL, cTR, cBR, cBL, toCol32(active ? colA : colB, active ? 0.85f : 0.45f));
    dl->AddQuad(cTL, cTR, cBR, cBL, active ? IM_COL32(255, 255, 255, 240) : toCol32(colA, 0.75f), 1.8f);
    ImVec2 ctaSz = calcTextScaled(1.05f, footerCta);
    drawTextScaled(dl, 1.05f,
        { ctaP0.x + (ctaP1.x - ctaP0.x - ctaSz.x) * 0.5f, ctaP0.y + (ctaP1.y - ctaP0.y - ctaSz.y) * 0.5f },
        IM_COL32(255, 255, 255, 255), footerCta);

    return clicked;
}

static void drawArenaPowerUp3D(GLuint arenaProg, const MeshLibrary& meshes, const ArenaPowerUp& orb, float t) {
    if (!orb.active) return;
    glm::vec3 col = powerUpColor(orb.type);
    float bobY = 1.05f + std::sin(t * 4.0f) * 0.20f;

    auto drawPart = [&](const Mesh& mesh, const glm::mat4& m, const glm::vec3& baseCol, const glm::vec3& em) {
        glUniformMatrix4fv(glGetUniformLocation(arenaProg, "uModel"), 1, GL_FALSE, glm::value_ptr(m));
        glUniform3fv(glGetUniformLocation(arenaProg, "uBaseColor"), 1, glm::value_ptr(baseCol));
        glUniform3fv(glGetUniformLocation(arenaProg, "uEmissive"), 1, glm::value_ptr(em));
        glUniform1f(glGetUniformLocation(arenaProg, "uMetallic"), 0.2f);
        glUniform1f(glGetUniformLocation(arenaProg, "uRoughness"), 0.15f);
        glUniform3fv(glGetUniformLocation(arenaProg, "uRimColor"), 1, glm::value_ptr(col));
        glUniform1i(glGetUniformLocation(arenaProg, "uMaterialType"), 0);
        mesh.draw();
        };

    glm::mat4 coreM = glm::scale(glm::translate(glm::mat4(1.0f), { orb.pos.x, bobY, orb.pos.z }), glm::vec3(0.55f));
    drawPart(meshes.sphere, coreM, col, col * 2.6f);

    glm::mat4 ringM = glm::translate(glm::mat4(1.0f), { orb.pos.x, bobY, orb.pos.z });
    ringM = glm::rotate(ringM, t * 2.8f, { 0.35f, 1.0f, 0.25f });
    ringM = glm::scale(ringM, { 1.15f, 0.55f, 1.15f });
    drawPart(meshes.torus, ringM, col, col * 1.9f);

    float pulse = 1.55f + std::sin(t * 5.0f) * 0.22f;
    glm::mat4 gndM = glm::scale(glm::translate(glm::mat4(1.0f), { orb.pos.x, 0.08f, orb.pos.z }), { pulse, 0.25f, pulse });
    drawPart(meshes.torus, gndM, col, col * 1.6f);
}

static void drawShockwaves3D(GLuint arenaProg, const MeshLibrary& meshes, const std::vector<ShockwaveVfx>& waves) {
    for (const auto& w : waves) {
        float fade = std::clamp(w.life / std::max(0.001f, w.maxLife), 0.0f, 1.0f);
        glm::mat4 m = glm::translate(glm::mat4(1.0f), { w.pos.x, w.yHeight, w.pos.z });
        m = glm::scale(m, { w.radius * 2.0f, w.thickness * fade, w.radius * 2.0f });

        glm::vec3 em = w.color * (3.4f * fade);
        glUniformMatrix4fv(glGetUniformLocation(arenaProg, "uModel"), 1, GL_FALSE, glm::value_ptr(m));
        glUniform3fv(glGetUniformLocation(arenaProg, "uBaseColor"), 1, glm::value_ptr(w.color));
        glUniform3fv(glGetUniformLocation(arenaProg, "uEmissive"), 1, glm::value_ptr(em));
        glUniform1f(glGetUniformLocation(arenaProg, "uMetallic"), 0.0f);
        glUniform1f(glGetUniformLocation(arenaProg, "uRoughness"), 0.1f);
        glUniform3fv(glGetUniformLocation(arenaProg, "uRimColor"), 1, glm::value_ptr(w.color));
        glUniform1i(glGetUniformLocation(arenaProg, "uMaterialType"), 0);
        meshes.torus.draw();
    }
}

static std::string shortArenaLabel(const ArenaTheme& a) {
    switch (a.styleId) {
    case 0: return "MMA CAGE";
    case 1: return "JUNGLE";
    case 2: return "STREETS";
    default: return "OPEN FIELD";
    }
}

static std::string stateToClipName(FighterState st) {
    switch (st) {
    case FighterState::Move:             return "walk";
    case FighterState::LightPunch:       return "punch";
    case FighterState::HeavyPunch:       return "heavy";
    case FighterState::SpecialOverdrive: return "heavy";
    case FighterState::Kick:             return "kick";
    case FighterState::Block:            return "block";
    case FighterState::HitStun:          return "hit";
    case FighterState::Defeated:         return "death";
    default:                             return "idle";
    }
}

static std::string moveVariantToClipName(FighterState st, MoveVariant mv) {
    if (st == FighterState::Move)     return "walk";
    if (st == FighterState::Block)    return "block";
    if (st == FighterState::HitStun)  return "hit";
    if (st == FighterState::Defeated) return "death";
    if (st == FighterState::Idle)     return "idle";

    switch (mv) {
    case MoveVariant::SpinningBackfist3:  return "finisher";
    case MoveVariant::UppercutLauncher:   return "uppercut";
    case MoveVariant::RoundhouseKick:     return "roundhouse";
    case MoveVariant::SpinningElbow:      return "elbow";
    case MoveVariant::SweepTakedown:      return "sweep";
    case MoveVariant::HeavyHook:
    case MoveVariant::SignatureOverdrive: return "heavy";
    case MoveVariant::LowKick:            return "kick";
    case MoveVariant::Jab1:
    case MoveVariant::Cross2:             return "punch";
    default:                              return stateToClipName(st);
    }
}

static std::string presetToModelKey(const std::string& presetName) {
    std::string lower = presetName;
    std::transform(lower.begin(), lower.end(), lower.begin(),
        [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (lower.find("kai") != std::string::npos) return "kai";
    if (lower.find("titan") != std::string::npos) return "titan";
    if (lower.find("spectre") != std::string::npos) return "spectre";
    if (lower.find("valkyrie") != std::string::npos) return "valkyrie";
    if (lower.find("brawler") != std::string::npos) return "brawler";
    if (lower.find("guardian") != std::string::npos) return "guardian";
    if (lower.find("technician") != std::string::npos) return "technician";
    if (lower.find("berserker") != std::string::npos) return "berserker";
    if (lower.find("prototype") != std::string::npos) return "prototype";
    return "player";
}

static void drawSculptedNexusHologram(GLuint holoProg, const MeshLibrary& meshes, float t) {
    glm::vec3 basePos(0.0f, 3.9f + std::sin(t * 2.2f) * 0.22f, -10.8f);
    glm::mat4 root = glm::translate(glm::mat4(1.0f), basePos);
    root = glm::rotate(root, std::sin(t * 0.65f) * 0.22f, { 0.0f, 1.0f, 0.0f });

    auto drawPart = [&](const Mesh& m, const glm::mat4& mat) {
        glUniformMatrix4fv(glGetUniformLocation(holoProg, "uModel"), 1, GL_FALSE, glm::value_ptr(mat));
        m.draw();
        };

    drawPart(meshes.sphere, glm::scale(glm::translate(root, { 0.0f, 1.65f, 0.0f }), { 0.95f, 1.15f, 0.95f }));
    drawPart(meshes.cylinder, glm::scale(glm::translate(root, { 0.0f, 1.02f, 0.0f }), { 0.38f, 0.42f, 0.38f }));
    drawPart(meshes.taperedTorso, glm::scale(glm::translate(root, { 0.0f, 0.15f, 0.0f }), { 2.35f, 1.65f, 1.10f }));
    drawPart(meshes.sphere, glm::scale(glm::translate(root, { -1.25f, 0.65f, 0.0f }), { 0.65f, 0.65f, 0.65f }));
    drawPart(meshes.sphere, glm::scale(glm::translate(root, { 1.25f, 0.65f, 0.0f }), { 0.65f, 0.65f, 0.65f }));

    glm::mat4 ring1 = glm::rotate(glm::translate(root, { 0.0f, 0.55f, 0.0f }), t * 0.9f, { 0.2f, 1.0f, 0.3f });
    drawPart(meshes.torus, glm::scale(ring1, { 3.8f, 1.4f, 3.8f }));
    glm::mat4 ring2 = glm::rotate(glm::translate(root, { 0.0f, 0.55f, 0.0f }), -t * 1.2f, { 0.8f, 0.2f, 0.4f });
    drawPart(meshes.torus, glm::scale(ring2, { 4.6f, 1.2f, 4.6f }));
}

int main() {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
#endif

    if (!glfwInit()) return -1;
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_CORE_PROFILE, GLFW_OPENGL_CORE_PROFILE);

    GLFWwindow* window = glfwCreateWindow(1520, 880, "NEURAL ARENA — NEXUS", nullptr, nullptr);
    if (!window) { glfwTerminate(); return -1; }
    glfwMakeContextCurrent(window);
    glfwSwapInterval(1);

    if (!gladLoadGLLoader((GLADloadproc)glfwGetProcAddress)) return -1;
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_MULTISAMPLE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    applyVibrantTheme();
    static const ImWchar arabicRanges[] = { 0x0020, 0x00FF, 0x0600, 0x06FF, 0xFE70, 0xFEFF, 0 };
    if (std::ifstream("C:/Windows/Fonts/tahoma.ttf").good()) {
        io.Fonts->AddFontFromFileTTF("C:/Windows/Fonts/tahoma.ttf", 19.0f, nullptr, arabicRanges);
    }
    else if (std::ifstream("C:/Windows/Fonts/arial.ttf").good()) {
        io.Fonts->AddFontFromFileTTF("C:/Windows/Fonts/arial.ttf", 19.0f, nullptr, arabicRanges);
    }
    ImGui_ImplGlfw_InitForOpenGL(window, true);
    ImGui_ImplOpenGL3_Init("#version 330");

    GLuint shadowProg = buildProgram("assets/shaders/shadow.vert", "assets/shaders/shadow.frag");
    GLuint skinnedShadowProg = buildProgram("assets/shaders/shadow_skinned.vert", "assets/shaders/shadow.frag");
    GLuint skyProg = buildProgram("assets/shaders/sky.vert", "assets/shaders/sky.frag");
    GLuint arenaProg = buildProgram("assets/shaders/arena.vert", "assets/shaders/arena.frag");
    GLuint skinnedProg = buildProgram("assets/shaders/skinned.vert", "assets/shaders/skinned.frag");
    GLuint holoProg = buildProgram("assets/shaders/hologram.vert", "assets/shaders/hologram.frag");
    GLuint postProg = buildProgram("assets/shaders/post.vert", "assets/shaders/post.frag");

    ShadowMap shadowMap;
    shadowMap.init();
    HdrPipeline hdrPipe;

    MeshLibrary meshes;
    meshes.init();
    ParticleSystem particles;

    SoundEngine sound;
    sound.loadDirectory("assets/audio");
    sound.start();
    AdaptiveCombatAI combatAI;
    NexusAI nexus("config/nexus_personality.json", "data/nexus_memory.json");
    VoiceSystem voice;
    nexus.start();
    voice.start();

    auto playableRoster = getPlayableRoster();
    auto opponentRoster = getOpponentRoster();
    auto arenaThemes = getArenaThemes();

    const std::vector<std::pair<glm::vec3, glm::vec3>> fighterGradients = {
        {{0.00f, 0.86f, 1.00f}, {0.10f, 0.34f, 0.98f}}, // KAI-09
        {{1.00f, 0.74f, 0.08f}, {0.96f, 0.22f, 0.14f}}, // TITAN-X
        {{0.72f, 0.18f, 1.00f}, {1.00f, 0.16f, 0.64f}}, // SPECTRE
        {{0.08f, 0.92f, 0.52f}, {0.02f, 0.68f, 0.92f}}  // VALKYRIE
    };

    const std::vector<std::pair<glm::vec3, glm::vec3>> enemyGradients = {
        {{0.96f, 0.20f, 0.24f}, {0.62f, 0.06f, 0.18f}}, // BRAWLER
        {{0.22f, 0.54f, 1.00f}, {0.10f, 0.22f, 0.72f}}, // GUARDIAN
        {{1.00f, 0.66f, 0.10f}, {0.86f, 0.26f, 0.08f}}, // TECHNICIAN
        {{0.98f, 0.32f, 0.12f}, {0.72f, 0.08f, 0.28f}}, // BERSERKER
        {{0.84f, 0.18f, 0.96f}, {0.36f, 0.08f, 0.76f}}  // PROTOTYPE
    };

    const std::vector<QuickChatOption> quickChats = {
        {"Fuck you!",       "Fuck you, NEXUS!",              {0.92f, 0.12f, 0.24f}, {0.58f, 0.04f, 0.18f}},
        {"You are trash!",  "You are trash, NEXUS!",         {0.98f, 0.34f, 0.10f}, {0.78f, 0.12f, 0.16f}},
        {"Too easy!",       "This fight is way too easy!",   {0.98f, 0.70f, 0.08f}, {0.90f, 0.36f, 0.06f}},
        {"Is that all?",    "Is that all you've got?!",      {0.86f, 0.16f, 0.78f}, {0.48f, 0.10f, 0.86f}},
        {"Come at me!",     "Bring your worst, come at me!", {0.56f, 0.22f, 0.98f}, {0.20f, 0.34f, 0.94f}},
        {"Nice try!",       "Nice try, not even close!",     {0.06f, 0.76f, 0.96f}, {0.08f, 0.40f, 0.92f}},
        {"Good game!",      "Good game, NEXUS!",             {0.08f, 0.86f, 0.46f}, {0.04f, 0.60f, 0.74f}},
        {"Respect.",        "Respect, that was a good fight.",{0.14f, 0.62f, 0.94f},{0.08f, 0.84f, 0.66f}}
    };

    std::vector<std::unique_ptr<SkinnedCharacter>> playerModels(playableRoster.size());
    for (size_t i = 0; i < playableRoster.size(); ++i) {
        playerModels[i] = std::make_unique<SkinnedCharacter>();
        playerModels[i]->loadAuto(presetToModelKey(playableRoster[i].name), "player");
    }
    std::vector<std::unique_ptr<SkinnedCharacter>> enemyModels(opponentRoster.size());
    for (size_t i = 0; i < opponentRoster.size(); ++i) {
        enemyModels[i] = std::make_unique<SkinnedCharacter>();
        enemyModels[i]->loadAuto(presetToModelKey(opponentRoster[i].name), "enemy");
    }

    int selectedPlayerIdx = 0;
    int selectedEnemyIdx = 0;
    int selectedArenaIdx = 0;

    GameScreen currentScreen = GameScreen::Title;
    GameMode   gameMode = GameMode::FreeMode;
    int modeHighlightIdx = 0;
    int currentLevel = 0;
    int highestClearedLevel = -1;
    bool levelModeChampion = false;
    const int totalLevels = static_cast<int>(opponentRoster.size());

    Fighter player, enemy;
    player.applyPreset(playableRoster[selectedPlayerIdx]);
    enemy.applyPreset(opponentRoster[selectedEnemyIdx]);
    enemy.reset({ -1.9f, 0.0f, 1.2f }, 1.15f);
    player.reset({ 1.9f, 0.0f, 1.2f }, -1.15f);

    bool showMoveList = true;
    bool matchEnded = false;
    bool voiceEnabled = true;
    bool sfxEnabled = true;
    bool awakeningSent = false;

    constexpr int ROUNDS_TO_WIN = 2;
    int playerRoundsWon = 0;
    int enemyRoundsWon = 0;
    int roundNumber = 1;
    float roundTimer = 99.0f;
    float roundIntroTimer = 0.0f;
    float roundEndTimer = 0.0f;
    bool roundOver = false;
    bool fightCalloutFired = false;
    std::string roundBannerText;

    glm::vec3 playerVel(0.0f);
    glm::vec3 enemyVel(0.0f);
    float playerTargetYaw = -1.5708f;
    float enemyTargetYaw = 1.5708f;
    float playerGuard = 100.0f;
    float enemyGuard = 100.0f;
    float playerGuardBrokenTimer = 0.0f;
    float enemyGuardBrokenTimer = 0.0f;
    float playerFuryTimer = 0.0f;
    float enemyFuryTimer = 0.0f;
    float playerOverclockTimer = 0.0f;
    float playerAegisTimer = 0.0f;
    float playerTauntTimer = 0.0f;
    float playerTauntCooldown = 0.0f;

    FighterState bufferedAttack = FighterState::Idle;
    MoveVariant  activePlayerMove = MoveVariant::None;
    MoveVariant  bufferedMoveVar = MoveVariant::None;
    int          jabChainStep = 0;
    float        jabChainResetTimer = 0.0f;
    float        enemySlowTimer = 0.0f;
    float        inputBufferTimer = 0.0f;

    ArenaPowerUp arenaOrb;
    float orbSpawnTimer = 9.0f;
    std::vector<ShockwaveVfx> shockwaves;

    std::vector<ChatEntry> chatHistory;
    std::vector<FloatingPopup> popups;

    glm::vec3 smoothCamPos(0.0f, 2.8f, 8.6f);
    glm::vec3 smoothCamTarget(0.0f, 1.35f, 0.0f);
    float impactZoom = 0.0f;

    float holoInstability = 0.15f;
    glm::vec3 holoColor = arenaThemes[0].primaryColor;
    glm::vec3 hitLightPos(0.0f, 1.5f, 0.0f);
    glm::vec3 hitLightColor(0.05f, 0.90f, 1.0f);
    float hitLightPower = 0.0f;
    float camShake = 0.0f;
    float titleSparkTimer = 0.0f;

    float hitStopTimer = 0.0f;
    float koSlowMoTimer = 0.0f;
    float crowdExcitement = 0.25f;
    float enemyStrafeSign = 1.0f;
    float enemyStrafeTimer = 1.2f;

    double lastCommentTime = 0.0;
    double lastQuickChatTime = -5.0;
    float enemyDecisionTimer = 0.85f;
    bool keyLatch[512] = { false };

    auto pressedOnce = [&](int key) -> bool {
        bool down = glfwGetKey(window, key) == GLFW_PRESS;
        bool trig = down && !keyLatch[key];
        keyLatch[key] = down;
        return trig;
        };

    auto spawnPopup = [&](const glm::vec3& pos, const std::string& text, const ImVec4& col, float scale = 1.35f) {
        popups.push_back({ pos, text, col, 1.10f, 1.10f, scale });
        };

    auto spawnShockwave = [&](const glm::vec3& pos, const glm::vec3& col, float maxR, float duration, float yH = 0.22f, float thick = 0.65f) {
        shockwaves.push_back({ pos, col, 0.45f, maxR, duration, duration, yH, thick });
        };

    auto syncLevelSelection = [&]() {
        currentLevel = std::clamp(currentLevel, 0, std::max(0, totalLevels - 1));
        selectedEnemyIdx = currentLevel;
        selectedArenaIdx = currentLevel % static_cast<int>(arenaThemes.size());
        };

    auto enterMode = [&](GameMode mode) {
        gameMode = mode;
        if (gameMode == GameMode::LevelMode) {
            if (levelModeChampion) {
                currentLevel = 0;
                highestClearedLevel = -1;
                levelModeChampion = false;
            }
            syncLevelSelection();
        }
        sound.play(SfxType::UiClick);
        currentScreen = GameScreen::CharacterSelect;
        };

    auto resetLevelRun = [&]() {
        currentLevel = 0;
        highestClearedLevel = -1;
        levelModeChampion = false;
        syncLevelSelection();
        sound.play(SfxType::UiClick);
        };

    auto beginRound = [&](bool keepPartialEnergy) {
        float savedPlayerEnergy = keepPartialEnergy ? (player.energy * 0.5f) : 0.0f;
        float savedEnemyEnergy = keepPartialEnergy ? (enemy.energy * 0.5f) : 0.0f;

        player.applyPreset(playableRoster[selectedPlayerIdx]);
        enemy.applyPreset(opponentRoster[selectedEnemyIdx]);
        enemy.reset({ -3.0f, 0.0f, 0.0f }, 1.5708f);
        player.reset({ 3.0f, 0.0f, 0.0f }, -1.5708f);
        playerTargetYaw = -1.5708f;
        enemyTargetYaw = 1.5708f;
        player.energy = savedPlayerEnergy;
        enemy.energy = savedEnemyEnergy;

        playerVel = glm::vec3(0.0f);
        enemyVel = glm::vec3(0.0f);
        playerGuard = 100.0f;
        enemyGuard = 100.0f;
        playerGuardBrokenTimer = 0.0f;
        enemyGuardBrokenTimer = 0.0f;
        playerFuryTimer = 0.0f;
        enemyFuryTimer = 0.0f;
        playerOverclockTimer = 0.0f;
        playerAegisTimer = 0.0f;
        playerTauntTimer = 0.0f;
        playerTauntCooldown = 0.0f;
        bufferedAttack = FighterState::Idle;
        activePlayerMove = MoveVariant::None;
        bufferedMoveVar = MoveVariant::None;
        jabChainStep = 0;
        jabChainResetTimer = 0.0f;
        enemySlowTimer = 0.0f;
        inputBufferTimer = 0.0f;

        arenaOrb.active = false;
        orbSpawnTimer = 9.0f;
        shockwaves.clear();
        roundTimer = 99.0f;
        roundIntroTimer = 1.65f;
        roundEndTimer = 0.0f;
        roundOver = false;
        fightCalloutFired = false;
        roundBannerText.clear();
        hitStopTimer = 0.0f;
        koSlowMoTimer = 0.0f;
        enemyDecisionTimer = 0.75f;
        crowdExcitement = 0.60f;
        popups.clear();

        sound.play(SfxType::UiClick, 0.9f);
        };

    auto startArenaMatch = [&]() {
        if (gameMode == GameMode::LevelMode) {
            syncLevelSelection();
        }
        playerRoundsWon = 0;
        enemyRoundsWon = 0;
        roundNumber = 1;
        matchEnded = false;
        holoColor = arenaThemes[selectedArenaIdx].primaryColor;
        currentScreen = GameScreen::Arena;

        sound.setInMatch(true);
        sound.setArenaStyle(arenaThemes[selectedArenaIdx].styleId);
        sound.play(SfxType::CrowdCheer, 0.85f);

        beginRound(false);

        const std::string& loc = arenaThemes[selectedArenaIdx].id;
        std::string ctx = (gameMode == GameMode::LevelMode)
            ? ("level_" + std::to_string(currentLevel + 1) + "_vs_" + enemy.preset.name)
            : ("fighting_" + enemy.preset.name);

        if (!awakeningSent) {
            awakeningSent = true;
            nexus.sendGameplayEvent("awakening", combatAI.buildGameStateJson("awakening", loc));
        }
        else {
            nexus.sendGameplayEvent("match_started", combatAI.buildGameStateJson(ctx, loc));
        }
        };

    double prevTime = glfwGetTime();
    while (!glfwWindowShouldClose(window)) {
        double now = glfwGetTime();
        float dt = std::min(0.05f, static_cast<float>(now - prevTime));
        prevTime = now;
        float t = static_cast<float>(now);

        glfwPollEvents();
        hitLightPower = std::max(0.0f, hitLightPower - dt * 4.5f);
        camShake = std::max(0.0f, camShake - dt * 2.8f);
        impactZoom = std::max(0.0f, impactZoom - dt * 2.4f);
        crowdExcitement = std::max(0.22f, crowdExcitement - dt * 0.14f);

        const auto& activeArena = arenaThemes[selectedArenaIdx];
        sound.setInMatch(currentScreen == GameScreen::Arena);
        sound.setArenaStyle(activeArena.styleId);
        sound.setCrowdExcitement(crowdExcitement);
        sound.setEnabled(sfxEnabled);

        auto& activePlayerModel = *playerModels[selectedPlayerIdx];
        auto& activeEnemyModel = *enemyModels[selectedEnemyIdx];

        for (auto& pop : popups) {
            pop.life -= dt;
            pop.worldPos.y += dt * 1.15f;
        }
        popups.erase(
            std::remove_if(popups.begin(), popups.end(), [](const FloatingPopup& p) { return p.life <= 0.0f; }),
            popups.end());

        for (auto& sw : shockwaves) {
            sw.life -= dt;
            float prog = 1.0f - std::clamp(sw.life / std::max(0.001f, sw.maxLife), 0.0f, 1.0f);
            sw.radius = 0.45f + (sw.maxRadius - 0.45f) * (1.0f - (1.0f - prog) * (1.0f - prog));
        }
        shockwaves.erase(
            std::remove_if(shockwaves.begin(), shockwaves.end(), [](const ShockwaveVfx& s) { return s.life <= 0.0f; }),
            shockwaves.end());

        // ---------------- SCREEN INPUT & LOGIC ----------------
        if (currentScreen == GameScreen::Title) {
            enemy.applyPreset(opponentRoster[selectedEnemyIdx]);
            player.applyPreset(playableRoster[selectedPlayerIdx]);
            enemy.position = { -2.05f, 0.0f, 1.1f };
            enemy.yaw = 1.10f + std::sin(t * 0.9f) * 0.06f;
            enemy.state = FighterState::Idle;
            player.position = { 2.05f, 0.0f, 1.1f };
            player.yaw = -1.10f - std::sin(t * 0.9f) * 0.06f;
            player.state = FighterState::Idle;
            holoColor = activeArena.primaryColor;

            if (activePlayerModel.isLoaded()) { activePlayerModel.playClip("idle"); activePlayerModel.update(dt); }
            if (activeEnemyModel.isLoaded()) { activeEnemyModel.playClip("idle");  activeEnemyModel.update(dt); }
            particles.update(dt);

            titleSparkTimer -= dt;
            if (titleSparkTimer <= 0.0f) {
                titleSparkTimer = 0.22f;
                glm::vec3 sparkCol = (std::rand() % 2 == 0) ? activeArena.primaryColor : activeArena.secondaryColor;
                particles.spawnBurst({ (std::rand() % 90 - 45) * 0.1f, 0.35f, (std::rand() % 50 - 25) * 0.1f }, sparkCol, 5, 3.2f);
            }

            if (pressedOnce(GLFW_KEY_ENTER) || pressedOnce(GLFW_KEY_KP_ENTER)) {
                sound.play(SfxType::UiClick);
                currentScreen = GameScreen::ModeSelect;
            }
            if (pressedOnce(GLFW_KEY_ESCAPE)) glfwSetWindowShouldClose(window, true);
        }
        else if (currentScreen == GameScreen::ModeSelect) {
            enemy.applyPreset(opponentRoster[selectedEnemyIdx]);
            player.applyPreset(playableRoster[selectedPlayerIdx]);
            enemy.position = { -2.25f, 0.0f, 0.8f };
            enemy.yaw = 1.00f + std::sin(t * 0.8f) * 0.05f;
            enemy.state = FighterState::Idle;
            player.position = { 2.25f, 0.0f, 0.8f };
            player.yaw = -1.00f - std::sin(t * 0.8f) * 0.05f;
            player.state = FighterState::Idle;
            holoColor = activeArena.primaryColor;

            if (activePlayerModel.isLoaded()) { activePlayerModel.playClip("idle"); activePlayerModel.update(dt); }
            if (activeEnemyModel.isLoaded()) { activeEnemyModel.playClip("idle");  activeEnemyModel.update(dt); }
            particles.update(dt);

            if (pressedOnce(GLFW_KEY_LEFT) || pressedOnce(GLFW_KEY_A)) {
                modeHighlightIdx = 0;
                sound.play(SfxType::UiClick);
            }
            if (pressedOnce(GLFW_KEY_RIGHT) || pressedOnce(GLFW_KEY_D)) {
                modeHighlightIdx = 1;
                sound.play(SfxType::UiClick);
            }
            if (pressedOnce(GLFW_KEY_1)) enterMode(GameMode::FreeMode);
            if (pressedOnce(GLFW_KEY_2)) enterMode(GameMode::LevelMode);
            if (pressedOnce(GLFW_KEY_ENTER) || pressedOnce(GLFW_KEY_KP_ENTER)) {
                enterMode(modeHighlightIdx == 0 ? GameMode::FreeMode : GameMode::LevelMode);
            }
            if (pressedOnce(GLFW_KEY_ESCAPE)) {
                sound.play(SfxType::UiClick);
                currentScreen = GameScreen::Title;
            }
        }
        else if (currentScreen == GameScreen::CharacterSelect) {
            if (gameMode == GameMode::LevelMode) {
                syncLevelSelection();
            }
            enemy.applyPreset(opponentRoster[selectedEnemyIdx]);
            player.applyPreset(playableRoster[selectedPlayerIdx]);

            enemy.position = { -1.85f, 0.0f, 0.25f };
            enemy.yaw = 0.65f + std::sin(t * 1.1f) * 0.08f;
            enemy.state = FighterState::Idle;

            player.position = { 1.85f, 0.0f, 0.25f };
            player.yaw = -0.65f - std::sin(t * 1.1f) * 0.08f;
            player.state = FighterState::Idle;

            holoColor = activeArena.primaryColor;

            if (activePlayerModel.isLoaded()) { activePlayerModel.playClip("idle"); activePlayerModel.update(dt); }
            if (activeEnemyModel.isLoaded()) { activeEnemyModel.playClip("idle");  activeEnemyModel.update(dt); }
            particles.update(dt);

            if (pressedOnce(GLFW_KEY_ENTER) || pressedOnce(GLFW_KEY_KP_ENTER)) {
                sound.play(SfxType::UiClick);
                startArenaMatch();
            }
            if (pressedOnce(GLFW_KEY_ESCAPE)) {
                sound.play(SfxType::UiClick);
                currentScreen = GameScreen::ModeSelect;
            }
        }
        else if (currentScreen == GameScreen::Arena) {
            if (pressedOnce(GLFW_KEY_TAB) || pressedOnce(GLFW_KEY_H)) showMoveList = !showMoveList;
            if (pressedOnce(GLFW_KEY_ESCAPE)) currentScreen = GameScreen::CharacterSelect;

            if (matchEnded && (pressedOnce(GLFW_KEY_ENTER) || pressedOnce(GLFW_KEY_KP_ENTER))) {
                bool won = (playerRoundsWon >= ROUNDS_TO_WIN);
                if (gameMode == GameMode::LevelMode && won) {
                    if (currentLevel + 1 < totalLevels) {
                        currentLevel++;
                        syncLevelSelection();
                        startArenaMatch();
                    }
                    else {
                        resetLevelRun();
                        startArenaMatch();
                    }
                }
                else {
                    startArenaMatch();
                }
            }

            float simDt = dt;
            if (hitStopTimer > 0.0f) {
                hitStopTimer -= dt;
                simDt = 0.0f;
            }
            else if (koSlowMoTimer > 0.0f) {
                koSlowMoTimer -= dt;
                simDt = dt * 0.24f;
            }

            particles.update(simDt > 0.0f ? simDt : dt * 0.15f);

            if (roundIntroTimer > 0.0f) {
                roundIntroTimer -= dt;
                if (roundIntroTimer <= 0.45f && !fightCalloutFired) {
                    fightCalloutFired = true;
                    sound.play(SfxType::CrowdCheer, 0.85f);
                }
            }

            if (roundOver && !matchEnded) {
                roundEndTimer -= dt;
                if (roundEndTimer <= 0.0f) {
                    roundNumber++;
                    beginRound(true);
                }
            }

            bool combatLive = (!matchEnded && !roundOver && roundIntroTimer <= 0.35f);

            if (simDt > 0.0f) {
                playerGuardBrokenTimer = std::max(0.0f, playerGuardBrokenTimer - simDt);
                enemyGuardBrokenTimer = std::max(0.0f, enemyGuardBrokenTimer - simDt);
                playerFuryTimer = std::max(0.0f, playerFuryTimer - simDt);
                enemyFuryTimer = std::max(0.0f, enemyFuryTimer - simDt);
                playerOverclockTimer = std::max(0.0f, playerOverclockTimer - simDt);
                playerAegisTimer = std::max(0.0f, playerAegisTimer - simDt);
                playerTauntTimer = std::max(0.0f, playerTauntTimer - simDt);
                playerTauntCooldown = std::max(0.0f, playerTauntCooldown - simDt);
                inputBufferTimer = std::max(0.0f, inputBufferTimer - simDt);
                jabChainResetTimer = std::max(0.0f, jabChainResetTimer - simDt);
                enemySlowTimer = std::max(0.0f, enemySlowTimer - simDt);

                if (jabChainResetTimer <= 0.0f) jabChainStep = 0;
                if (!isAttackState(player.state)) activePlayerMove = MoveVariant::None;

                if (playerOverclockTimer > 0.0f) {
                    player.stamina = std::min(100.0f, player.stamina + simDt * 28.0f);
                }
                if (player.state != FighterState::Block && playerGuardBrokenTimer <= 0.0f) {
                    playerGuard = std::min(100.0f, playerGuard + simDt * 18.0f);
                }
                if (enemy.state != FighterState::Block && enemyGuardBrokenTimer <= 0.0f) {
                    enemyGuard = std::min(100.0f, enemyGuard + simDt * 18.0f);
                }

                if (combatLive) {
                    roundTimer = std::max(0.0f, roundTimer - simDt);
                }

                // Dynamic Arena Power-Up Orb Spawning & Collection
                if (combatLive) {
                    if (!arenaOrb.active) {
                        orbSpawnTimer -= simDt;
                        if (orbSpawnTimer <= 0.0f) {
                            float ang = static_cast<float>(std::rand() % 360) * 0.017453f;
                            float rad = 2.6f + static_cast<float>(std::rand() % 100) / 35.0f;
                            arenaOrb.pos = { std::cos(ang) * rad, 0.0f, std::sin(ang) * rad };
                            int rType = std::rand() % 3;
                            arenaOrb.type = (rType == 0) ? PowerUpType::Health
                                : (rType == 1) ? PowerUpType::Energy : PowerUpType::Fury;
                            arenaOrb.lifetime = 13.0f;
                            arenaOrb.active = true;
                            sound.play(SfxType::UiClick, 1.0f);
                            particles.spawnBurst(arenaOrb.pos + glm::vec3(0, 1.0f, 0), powerUpColor(arenaOrb.type), 20, 4.5f);
                        }
                    }
                    else {
                        arenaOrb.lifetime -= simDt;
                        if (arenaOrb.lifetime <= 0.0f) {
                            arenaOrb.active = false;
                            orbSpawnTimer = 10.0f;
                        }
                        else {
                            auto tryPickup = [&](Fighter& f, float& furyT, bool isPlayer) {
                                if (!arenaOrb.active || f.state == FighterState::Defeated) return;
                                glm::vec2 d(f.position.x - arenaOrb.pos.x, f.position.z - arenaOrb.pos.z);
                                if (glm::length(d) < 1.35f) {
                                    glm::vec3 col = powerUpColor(arenaOrb.type);
                                    if (arenaOrb.type == PowerUpType::Health) {
                                        f.health = std::min(f.maxHealth, f.health + 55.0f);
                                    }
                                    else if (arenaOrb.type == PowerUpType::Energy) {
                                        f.energy = std::min(100.0f, f.energy + 50.0f);
                                    }
                                    else {
                                        furyT = 7.0f;
                                    }
                                    sound.play(SfxType::PerfectBlock, 1.05f);
                                    sound.play(SfxType::CrowdCheer, 0.75f);
                                    crowdExcitement = std::min(1.0f, crowdExcitement + 0.28f);
                                    particles.spawnBurst(f.position + glm::vec3(0, 1.2f, 0), col, 28, 6.5f);
                                    hitLightPos = f.position + glm::vec3(0, 1.2f, 0);
                                    hitLightColor = col;
                                    hitLightPower = 1.4f;
                                    spawnPopup(f.position + glm::vec3(0, 2.2f, 0),
                                        (isPlayer ? "" : "ENEMY ") + powerUpLabel(arenaOrb.type) + "!",
                                        ImVec4(col.r, col.g, col.b, 1.0f), 1.55f);
                                    arenaOrb.active = false;
                                    orbSpawnTimer = 12.0f + static_cast<float>(std::rand() % 4);
                                }
                                };
                            tryPickup(player, playerFuryTimer, true);
                            tryPickup(enemy, enemyFuryTimer, false);
                        }
                    }
                }

                // Helper: Execute Player Move (Combo Chain, Directional Moves & Unique Signature Overdrives)
                auto executePlayerMove = [&](MoveVariant mv) -> bool {
                    FighterState baseState = FighterState::LightPunch;
                    if (mv == MoveVariant::HeavyHook || mv == MoveVariant::UppercutLauncher ||
                        mv == MoveVariant::SpinningElbow || mv == MoveVariant::SpinningBackfist3) {
                        baseState = FighterState::HeavyPunch;
                    }
                    else if (mv == MoveVariant::LowKick || mv == MoveVariant::RoundhouseKick ||
                        mv == MoveVariant::SweepTakedown) {
                        baseState = FighterState::Kick;
                    }
                    else if (mv == MoveVariant::SignatureOverdrive) {
                        baseState = FighterState::SpecialOverdrive;
                    }

                    if (!player.triggerAttack(baseState)) return false;
                    activePlayerMove = mv;

                    glm::vec3 toE = enemy.position - player.position;
                    toE.y = 0.0f;
                    float dE = glm::length(toE);
                    glm::vec3 fwd = (dE > 0.05f) ? (toE / dE) : glm::vec3(std::sin(player.yaw), 0.0f, std::cos(player.yaw));

                    if (dE > 0.05f) {
                        playerTargetYaw = std::atan2(fwd.x, fwd.z);
                        player.yaw = rotateTowardsAngle(player.yaw, playerTargetYaw, 2.8f);
                    }

                    if (mv == MoveVariant::Jab1) {
                        combatAI.recordPlayerAction(CombatAction::LightPunch);
                        player.activeMoveBanner = "JAB";
                        if (dE > 1.3f && dE < 3.4f) playerVel += fwd * 3.2f;
                    }
                    else if (mv == MoveVariant::Cross2) {
                        combatAI.recordPlayerAction(CombatAction::LightPunch);
                        player.activeMoveBanner = "STRAIGHT CROSS";
                        if (dE > 1.3f && dE < 3.6f) playerVel += fwd * 4.2f;
                    }
                    else if (mv == MoveVariant::SpinningBackfist3) {
                        combatAI.recordPlayerAction(CombatAction::HeavyPunch);
                        player.activeMoveBanner = "3-HIT SPINNING BACKFIST!";
                        if (dE > 1.3f && dE < 4.0f) playerVel += fwd * 6.0f;
                        if (dE < 2.35f && enemy.state != FighterState::Block) {
                            enemy.health = std::max(0.0f, enemy.health - 10.0f);
                            enemyVel += fwd * 5.5f;
                            particles.spawnBurst(enemy.position + glm::vec3(0, 1.3f, 0), { 0.1f, 0.95f, 1.0f }, 24, 7.5f);
                            spawnPopup(enemy.position + glm::vec3(0, 2.1f, 0), "BACKFIST FINISHER!", ImVec4(0.15f, 0.96f, 1.0f, 1.0f), 1.55f);
                        }
                    }
                    else if (mv == MoveVariant::HeavyHook) {
                        combatAI.recordPlayerAction(CombatAction::HeavyPunch);
                        player.activeMoveBanner = "OVERHAND HOOK";
                        if (dE > 1.4f && dE < 4.0f) playerVel += fwd * 5.2f;
                    }
                    else if (mv == MoveVariant::UppercutLauncher) {
                        combatAI.recordPlayerAction(CombatAction::HeavyPunch);
                        player.activeMoveBanner = "RISING UPPERCUT LAUNCHER";
                        if (dE > 1.2f && dE < 3.8f) playerVel += fwd * 5.8f;
                        if (dE < 2.25f && enemy.state != FighterState::Block) {
                            enemy.health = std::max(0.0f, enemy.health - 8.0f);
                            enemyVel += fwd * 8.5f;
                            spawnShockwave(player.position, { 1.0f, 0.72f, 0.14f }, 2.6f, 0.35f, 0.8f, 0.45f);
                            spawnPopup(enemy.position + glm::vec3(0, 2.2f, 0), "UPPERCUT LAUNCH!", ImVec4(1.0f, 0.82f, 0.16f, 1.0f), 1.55f);
                        }
                    }
                    else if (mv == MoveVariant::LowKick) {
                        combatAI.recordPlayerAction(CombatAction::Kick);
                        player.activeMoveBanner = "LOW CALF KICK";
                        if (dE > 1.4f && dE < 3.8f) playerVel += fwd * 4.2f;
                        if (dE < 2.45f && enemy.state != FighterState::Block) {
                            enemySlowTimer = 3.0f;
                            spawnPopup(enemy.position + glm::vec3(0, 1.5f, 0), "LEG SLOWED!", ImVec4(0.35f, 0.88f, 1.0f, 1.0f), 1.30f);
                        }
                    }
                    else if (mv == MoveVariant::RoundhouseKick) {
                        combatAI.recordPlayerAction(CombatAction::Kick);
                        player.activeMoveBanner = "HIGH ROUNDHOUSE KICK";
                        if (dE > 1.4f && dE < 4.3f) playerVel += fwd * 6.4f;
                        if (dE < 2.60f && enemy.state == FighterState::Block) {
                            enemyGuard = std::max(0.0f, enemyGuard - 24.0f);
                        }
                    }
                    else if (mv == MoveVariant::SpinningElbow) {
                        combatAI.recordPlayerAction(CombatAction::HeavyPunch);
                        player.activeMoveBanner = "SPINNING ELBOW";
                        if (dE > 1.1f && dE < 3.2f) playerVel += fwd * 4.8f;
                        if (dE < 2.15f && isAttackState(enemy.state)) {
                            enemy.health = std::max(0.0f, enemy.health - 12.0f);
                            enemy.state = FighterState::HitStun;
                            hitStopTimer = 0.09f;
                            spawnPopup(enemy.position + glm::vec3(0, 2.1f, 0), "ELBOW COUNTER! -12", ImVec4(1.0f, 0.86f, 0.14f, 1.0f), 1.65f);
                        }
                    }
                    else if (mv == MoveVariant::SweepTakedown) {
                        combatAI.recordPlayerAction(CombatAction::Kick);
                        player.activeMoveBanner = "LEG SWEEP TAKEDOWN";
                        if (dE > 1.2f && dE < 3.6f) playerVel += fwd * 5.0f;
                        if (dE < 2.35f && enemy.state != FighterState::Block) {
                            enemy.state = FighterState::HitStun;
                            enemy.flashTimer = 0.30f;
                            enemyVel += fwd * 6.0f;
                            spawnShockwave(enemy.position, { 0.20f, 0.90f, 1.0f }, 2.8f, 0.38f, 0.14f, 0.50f);
                            spawnPopup(enemy.position + glm::vec3(0, 1.8f, 0), "SWEPT!", ImVec4(0.25f, 0.95f, 1.0f, 1.0f), 1.50f);
                        }
                    }
                    else if (mv == MoveVariant::SignatureOverdrive) {
                        combatAI.recordPlayerAction(CombatAction::HeavyPunch);
                        SignatureInfo sig = getFighterSignature(player.preset.name);

                        sound.play(SfxType::Overdrive, 1.15f);
                        sound.play(SfxType::CrowdCheer, 0.98f);
                        crowdExcitement = 1.0f;
                        impactZoom = 1.0f;
                        hitLightPos = player.position + glm::vec3(0, 1.3f, 0);
                        hitLightColor = sig.color;
                        hitLightPower = 2.2f;
                        camShake = 0.30f;

                        if (sig.kind == SignatureKind::NeuralBlitz) {
                            particles.spawnBurst(player.position + glm::vec3(0, 1.1f, 0), sig.color, 34, 8.5f);
                            spawnShockwave(player.position, sig.color, 3.2f, 0.42f, 1.0f, 0.45f);

                            if (dE > 1.55f) {
                                glm::vec3 dest = enemy.position - fwd * 1.45f;
                                if (glm::length(glm::vec2(dest.x, dest.z)) > 8.1f) {
                                    dest = glm::normalize(glm::vec3(dest.x, 0.0f, dest.z)) * 8.1f;
                                }
                                player.position = dest;
                            }
                            playerVel += fwd * 6.5f;
                            player.stamina = 100.0f;
                            playerOverclockTimer = 5.0f;

                            float shockDmg = 18.0f * (playerFuryTimer > 0.0f ? 1.35f : 1.0f);
                            enemy.health = std::max(0.0f, enemy.health - shockDmg);
                            enemy.flashTimer = 0.30f;
                            enemyVel += fwd * 5.0f;
                            hitStopTimer = 0.08f;

                            particles.spawnBurst(enemy.position + glm::vec3(0, 1.2f, 0), sig.color, 38, 9.5f);
                            spawnShockwave(enemy.position, sig.color, 4.0f, 0.45f, 0.9f, 0.50f);
                            spawnPopup(player.position + glm::vec3(0, 2.3f, 0), "NEURAL BLITZ! OVERCLOCK", ImVec4(0.10f, 0.95f, 1.0f, 1.0f), 1.65f);
                        }
                        else if (sig.kind == SignatureKind::SeismicQuake) {
                            spawnShockwave(player.position, sig.color, 6.2f, 0.60f, 0.16f, 0.90f);
                            spawnShockwave(player.position, { 1.0f, 0.24f, 0.14f }, 4.5f, 0.45f, 0.45f, 0.65f);
                            particles.spawnBurst(player.position + glm::vec3(0, 0.4f, 0), sig.color, 48, 10.5f);
                            camShake = 0.40f;

                            if (dE < 5.8f) {
                                float quakeDmg = 22.0f * (playerFuryTimer > 0.0f ? 1.35f : 1.0f);
                                enemy.health = std::max(0.0f, enemy.health - quakeDmg);
                                enemy.flashTimer = 0.35f;
                                enemyVel += fwd * 13.5f;

                                if (enemy.state == FighterState::Block || enemyGuard < 55.0f) {
                                    enemyGuard = 100.0f;
                                    enemyGuardBrokenTimer = 1.55f;
                                    enemy.state = FighterState::HitStun;
                                    spawnPopup(enemy.position + glm::vec3(0, 2.5f, 0), "QUAKE GUARD SHATTER!", ImVec4(1.0f, 0.40f, 0.14f, 1.0f), 1.65f);
                                }
                                hitStopTimer = 0.10f;
                                sound.play(SfxType::HeavyHit, 1.25f);
                                particles.spawnBurst(enemy.position + glm::vec3(0, 1.1f, 0), { 1.0f, 0.55f, 0.12f }, 36, 9.0f);
                                spawnPopup(enemy.position + glm::vec3(0, 1.9f, 0), "-" + std::to_string(static_cast<int>(std::round(quakeDmg))) + " QUAKE!", ImVec4(1.0f, 0.78f, 0.14f, 1.0f), 1.70f);
                            }
                            spawnPopup(player.position + glm::vec3(0, 2.3f, 0), "SEISMIC QUAKE!", ImVec4(1.0f, 0.68f, 0.12f, 1.0f), 1.75f);
                        }
                        else if (sig.kind == SignatureKind::PhantomBlink) {
                            particles.spawnBurst(player.position + glm::vec3(0, 1.1f, 0), sig.color, 34, 7.0f);
                            spawnShockwave(player.position, sig.color, 2.6f, 0.38f, 0.9f, 0.55f);

                            glm::vec3 enemyForward(std::sin(enemy.yaw), 0.0f, std::cos(enemy.yaw));
                            glm::vec3 behindPos = enemy.position - enemyForward * 1.45f;
                            float bLen = glm::length(glm::vec2(behindPos.x, behindPos.z));
                            if (bLen > 8.1f) {
                                behindPos = glm::normalize(glm::vec3(behindPos.x, 0.0f, behindPos.z)) * 8.1f;
                            }
                            player.position = behindPos;
                            glm::vec3 toBack = enemy.position - player.position;
                            toBack.y = 0.0f;
                            if (glm::length(toBack) > 0.05f) {
                                glm::vec3 bd = glm::normalize(toBack);
                                playerTargetYaw = std::atan2(bd.x, bd.z);
                                player.yaw = playerTargetYaw;
                                enemyVel += bd * 7.5f;
                            }

                            float stabDmg = 26.0f * (playerFuryTimer > 0.0f ? 1.35f : 1.0f);
                            enemy.health = std::max(0.0f, enemy.health - stabDmg);
                            enemy.state = FighterState::HitStun;
                            enemy.flashTimer = 0.38f;
                            enemyGuardBrokenTimer = std::max(enemyGuardBrokenTimer, 0.85f);
                            hitStopTimer = 0.095f;
                            sound.play(SfxType::HeavyHit, 1.15f);

                            particles.spawnBurst(player.position + glm::vec3(0, 1.1f, 0), { 1.0f, 0.16f, 0.68f }, 42, 8.8f);
                            spawnShockwave(player.position, { 1.0f, 0.16f, 0.68f }, 3.4f, 0.45f, 1.0f, 0.55f);
                            spawnPopup(player.position + glm::vec3(0, 2.3f, 0), "PHANTOM BLINK!", ImVec4(0.88f, 0.28f, 1.0f, 1.0f), 1.75f);
                            spawnPopup(enemy.position + glm::vec3(0, 1.9f, 0), "BACKSTAB -" + std::to_string(static_cast<int>(std::round(stabDmg))) + "!", ImVec4(1.0f, 0.25f, 0.72f, 1.0f), 1.65f);
                        }
                        else {
                            player.health = std::min(player.maxHealth, player.health + 70.0f);
                            playerGuard = 100.0f;
                            playerAegisTimer = 6.0f;

                            spawnShockwave(player.position, sig.color, 5.2f, 0.55f, 0.9f, 0.75f);
                            spawnShockwave(player.position, { 0.10f, 0.82f, 1.0f }, 4.2f, 0.45f, 0.22f, 0.55f);
                            particles.spawnBurst(player.position + glm::vec3(0, 1.2f, 0), sig.color, 44, 8.2f);
                            sound.play(SfxType::PerfectBlock, 1.2f);

                            if (dE < 4.8f) {
                                float novaDmg = 16.0f * (playerFuryTimer > 0.0f ? 1.35f : 1.0f);
                                enemy.health = std::max(0.0f, enemy.health - novaDmg);
                                enemy.flashTimer = 0.28f;
                                enemyVel += fwd * 10.5f;
                                spawnPopup(enemy.position + glm::vec3(0, 1.8f, 0), "-" + std::to_string(static_cast<int>(std::round(novaDmg))) + " NOVA", ImVec4(0.14f, 0.96f, 0.72f, 1.0f), 1.50f);
                            }
                            spawnPopup(player.position + glm::vec3(0, 2.3f, 0), "AEGIS NOVA! +70 HP & ARMOR", ImVec4(0.12f, 1.0f, 0.62f, 1.0f), 1.65f);
                        }
                    }
                    return true;
                    };

                // ---------------- PLAYER INPUT & 360° DIRECTIONAL TURNING ----------------
                if (combatLive && player.state != FighterState::Defeated) {
                    bool stunnedOrTaunting = (playerGuardBrokenTimer > 0.0f || playerTauntTimer > 0.0f);

                    if (!stunnedOrTaunting) {
                        glm::vec3 moveDir(0.0f);
                        if (glfwGetKey(window, GLFW_KEY_W) == GLFW_PRESS) moveDir.z -= 1.0f;
                        if (glfwGetKey(window, GLFW_KEY_S) == GLFW_PRESS) moveDir.z += 1.0f;
                        if (glfwGetKey(window, GLFW_KEY_A) == GLFW_PRESS) moveDir.x -= 1.0f;
                        if (glfwGetKey(window, GLFW_KEY_D) == GLFW_PRESS) moveDir.x += 1.0f;

                        bool holdingBlock = (glfwGetKey(window, GLFW_KEY_B) == GLFW_PRESS) && (playerGuard > 6.0f);
                        if (holdingBlock && player.canAct()) {
                            if (player.state != FighterState::Block) combatAI.recordPlayerAction(CombatAction::Block);
                            player.state = FighterState::Block;
                        }
                        else if (player.state == FighterState::Block) {
                            player.state = FighterState::Idle;
                        }

                        glm::vec3 toEnemy = enemy.position - player.position;
                        toEnemy.y = 0.0f;
                        bool hasMoveInput = (glm::length(moveDir) > 0.1f);

                        if (player.canAct() && player.state != FighterState::Block) {
                            if (hasMoveInput) {
                                moveDir = glm::normalize(moveDir);
                                float spdMult = 1.0f;
                                if (playerFuryTimer > 0.0f)      spdMult *= 1.15f;
                                if (playerOverclockTimer > 0.0f) spdMult *= 1.30f;

                                player.position += moveDir * player.preset.moveSpeed * spdMult * simDt;
                                player.state = FighterState::Move;
                                player.walkPhase += simDt * (11.5f * spdMult);

                                playerTargetYaw = std::atan2(moveDir.x, moveDir.z);
                                player.yaw = rotateTowardsAngle(player.yaw, playerTargetYaw, 15.0f * simDt);
                            }
                            else {
                                player.state = FighterState::Idle;
                                player.yaw = rotateTowardsAngle(player.yaw, playerTargetYaw, 12.0f * simDt);
                            }
                        }
                        else if (player.state == FighterState::Block || isAttackState(player.state)) {
                            if (glm::length(toEnemy) > 0.05f) {
                                playerTargetYaw = std::atan2(toEnemy.x, toEnemy.z);
                                player.yaw = rotateTowardsAngle(player.yaw, playerTargetYaw, 20.0f * simDt);
                            }
                        }

                        auto requestMove = [&](MoveVariant mv) {
                            if (!executePlayerMove(mv)) {
                                bufferedMoveVar = mv;
                                inputBufferTimer = 0.22f;
                            }
                            };

                        if (pressedOnce(GLFW_KEY_J)) {
                            jabChainStep = (jabChainStep % 3) + 1;
                            jabChainResetTimer = 0.95f;
                            MoveVariant jabMv = (jabChainStep == 1) ? MoveVariant::Jab1
                                : (jabChainStep == 2) ? MoveVariant::Cross2
                                : MoveVariant::SpinningBackfist3;
                            requestMove(jabMv);
                        }
                        if (pressedOnce(GLFW_KEY_K)) {
                            requestMove(hasMoveInput ? MoveVariant::UppercutLauncher : MoveVariant::HeavyHook);
                        }
                        if (pressedOnce(GLFW_KEY_L)) {
                            requestMove(hasMoveInput ? MoveVariant::RoundhouseKick : MoveVariant::LowKick);
                        }
                        if (pressedOnce(GLFW_KEY_I)) {
                            requestMove(MoveVariant::SpinningElbow);
                        }
                        if (pressedOnce(GLFW_KEY_O)) {
                            requestMove(MoveVariant::SweepTakedown);
                        }
                        if (pressedOnce(GLFW_KEY_U)) {
                            requestMove(MoveVariant::SignatureOverdrive);
                        }

                        if (inputBufferTimer > 0.0f && bufferedMoveVar != MoveVariant::None &&
                            player.canAct() && player.state != FighterState::Block) {
                            if (executePlayerMove(bufferedMoveVar)) {
                                bufferedMoveVar = MoveVariant::None;
                                inputBufferTimer = 0.0f;
                            }
                        }

                        if (pressedOnce(GLFW_KEY_SPACE) || pressedOnce(GLFW_KEY_LEFT_SHIFT)) {
                            glm::vec3 dodgeDir = hasMoveInput
                                ? glm::normalize(moveDir)
                                : glm::vec3(std::sin(player.yaw), 0.0f, std::cos(player.yaw));
                            if (player.triggerDodge(dodgeDir)) {
                                activePlayerMove = MoveVariant::None;
                                playerTargetYaw = std::atan2(dodgeDir.x, dodgeDir.z);
                                player.yaw = playerTargetYaw;
                                combatAI.recordPlayerAction(CombatAction::Dodge);
                                sound.play(SfxType::Dodge, 0.9f);
                                particles.spawnBurst(player.position + glm::vec3(0, 0.9f, 0), player.preset.accentColor, 14, 4.2f);
                            }
                        }

                        if (pressedOnce(GLFW_KEY_T) && player.canAct() && playerTauntCooldown <= 0.0f) {
                            playerTauntTimer = 0.45f;
                            playerTauntCooldown = 4.5f;
                            player.state = FighterState::Idle;
                            player.energy = std::min(100.0f, player.energy + 20.0f);
                            crowdExcitement = 1.0f;
                            sound.play(SfxType::CrowdCheer, 0.95f);
                            particles.spawnBurst(player.position + glm::vec3(0, 1.4f, 0), { 1.0f, 0.85f, 0.18f }, 24, 6.0f);
                            spawnPopup(player.position + glm::vec3(0, 2.2f, 0), "CROWD HYPE! +20 EN", ImVec4(1.0f, 0.86f, 0.20f, 1.0f), 1.45f);
                        }
                    }
                    else if (playerGuardBrokenTimer > 0.0f) {
                        player.state = FighterState::HitStun;
                        player.flashTimer = 0.15f;
                    }
                }

                // ---------------- ENEMY AI CONTROLLER ----------------
                auto weights = combatAI.getWeights();
                float levelAggroBoost = (gameMode == GameMode::LevelMode) ? (currentLevel * 0.07f) : 0.0f;
                if (combatLive && enemy.state != FighterState::Defeated && player.state != FighterState::Defeated) {
                    if (enemyGuardBrokenTimer > 0.0f) {
                        enemy.state = FighterState::HitStun;
                        enemy.flashTimer = 0.15f;
                    }
                    else {
                        glm::vec3 toPlayer = player.position - enemy.position;
                        toPlayer.y = 0.0f;
                        float dist = glm::length(toPlayer);
                        glm::vec3 fwd = (dist > 0.05f) ? (toPlayer / dist) : glm::vec3(0, 0, 1);

                        enemyDecisionTimer -= simDt;
                        enemyStrafeTimer -= simDt;
                        if (enemyStrafeTimer <= 0.0f) {
                            enemyStrafeTimer = 1.0f + static_cast<float>(std::rand() % 100) / 80.0f;
                            enemyStrafeSign = (std::rand() % 2 == 0) ? 1.0f : -1.0f;
                        }

                        bool isBrawler = (enemy.preset.name == "THE BRAWLER");
                        bool isGuardian = (enemy.preset.name == "THE GUARDIAN");
                        bool isTechnician = (enemy.preset.name == "THE TECHNICIAN");
                        bool isBerserker = (enemy.preset.name == "THE BERSERKER");
                        bool isPrototype = (enemy.preset.name == "THE PROTOTYPE");

                        float speedBoost = (isBerserker && enemy.health < enemy.maxHealth * 0.5f) ? 1.40f : 1.0f;
                        if (enemyFuryTimer > 0.0f) speedBoost *= 1.12f;
                        if (enemySlowTimer > 0.0f) speedBoost *= 0.65f;

                        bool chaseOrb = false;
                        if (arenaOrb.active && enemy.canAct() && enemy.state != FighterState::Block) {
                            float dOrbE = glm::length(arenaOrb.pos - enemy.position);
                            float dOrbP = glm::length(arenaOrb.pos - player.position);
                            bool needsOrb = (arenaOrb.type != PowerUpType::Health || enemy.health < enemy.maxHealth * 0.85f);
                            if (needsOrb && dOrbE < dOrbP + 1.2f && dist > 2.2f) {
                                chaseOrb = true;
                            }
                        }

                        if (enemy.canAct()) {
                            bool playerSwinging = isAttackState(player.state);
                            float guardChance = std::min(0.82f,
                                (isGuardian ? 0.68f : (isPrototype ? weights.blockHeavyBias : 0.22f)) + levelAggroBoost);

                            if (chaseOrb) {
                                glm::vec3 toOrb = arenaOrb.pos - enemy.position;
                                toOrb.y = 0.0f;
                                if (glm::length(toOrb) > 0.1f) {
                                    glm::vec3 dir = glm::normalize(toOrb);
                                    enemy.position += dir * enemy.preset.moveSpeed * speedBoost * simDt;
                                    enemyTargetYaw = std::atan2(dir.x, dir.z);
                                    enemy.state = FighterState::Move;
                                    enemy.walkPhase += simDt * 11.0f;
                                }
                            }
                            else if (playerSwinging && dist < 2.7f && (isTechnician || isPrototype) && (std::rand() % 100) < 35) {
                                glm::vec3 sideVec(-fwd.z * enemyStrafeSign, 0.0f, fwd.x * enemyStrafeSign);
                                if (enemy.triggerDodge(sideVec)) {
                                    enemyTargetYaw = std::atan2(sideVec.x, sideVec.z);
                                    sound.play(SfxType::Dodge, 0.7f);
                                }
                            }
                            else if (playerSwinging && dist < 2.6f && enemyGuard > 18.0f &&
                                (std::rand() % 100) < static_cast<int>(guardChance * 100)) {
                                enemy.state = FighterState::Block;
                                enemyTargetYaw = std::atan2(fwd.x, fwd.z);
                                enemyDecisionTimer = isGuardian ? 0.42f : 0.50f;
                            }
                            else if (dist > 1.95f && enemy.state != FighterState::Block) {
                                glm::vec3 moveVec = fwd;
                                if (isTechnician) {
                                    glm::vec3 sideVec(-fwd.z * enemyStrafeSign, 0.0f, fwd.x * enemyStrafeSign);
                                    moveVec = glm::normalize(fwd * 0.75f + sideVec * 0.65f);
                                }
                                enemy.position += moveVec * enemy.preset.moveSpeed * speedBoost * simDt;
                                enemyTargetYaw = std::atan2(moveVec.x, moveVec.z);
                                enemy.state = FighterState::Move;
                                enemy.walkPhase += simDt * 10.5f;
                            }
                            else if (enemyDecisionTimer <= 0.0f) {
                                enemy.state = FighterState::Idle;
                                enemyTargetYaw = std::atan2(fwd.x, fwd.z);
                                int roll = std::rand() % 100;
                                if (playerGuardBrokenTimer > 0.0f) {
                                    if (enemy.triggerAttack(FighterState::HeavyPunch)) enemyVel += fwd * 4.5f;
                                }
                                else if (enemy.energy >= 60.0f && roll < (isPrototype ? 30 : 20)) {
                                    if (enemy.triggerAttack(FighterState::SpecialOverdrive)) {
                                        enemyVel += fwd * 5.8f;
                                        sound.play(SfxType::Overdrive, 0.95f);
                                        spawnShockwave(enemy.position, enemy.preset.accentColor, 4.0f, 0.45f, 0.35f, 0.55f);
                                        crowdExcitement = std::min(1.0f, crowdExcitement + 0.35f);
                                    }
                                }
                                else if (isBrawler) {
                                    if (enemy.triggerAttack(roll < 55 ? FighterState::HeavyPunch : FighterState::LightPunch))
                                        enemyVel += fwd * 3.5f;
                                }
                                else if (isTechnician) {
                                    enemy.triggerAttack(roll < 55 ? FighterState::Kick : FighterState::LightPunch);
                                }
                                else if (isGuardian) {
                                    enemy.triggerAttack(roll < 60 ? FighterState::HeavyPunch : FighterState::Kick);
                                }
                                else {
                                    if (roll < 45) enemy.triggerAttack(FighterState::LightPunch);
                                    else if (roll < 75) enemy.triggerAttack(FighterState::Kick);
                                    else enemy.triggerAttack(FighterState::HeavyPunch);
                                }
                                float baseDelay = isBrawler ? 0.85f : (isTechnician ? 0.75f : 1.15f);
                                enemyDecisionTimer = std::max(0.45f, baseDelay - weights.aggressionLevel * 0.35f - levelAggroBoost);
                            }
                            else {
                                enemyTargetYaw = std::atan2(fwd.x, fwd.z);
                            }
                        }
                        else if (isAttackState(enemy.state) || enemy.state == FighterState::Block) {
                            enemyTargetYaw = std::atan2(fwd.x, fwd.z);
                        }

                        enemy.yaw = rotateTowardsAngle(enemy.yaw, enemyTargetYaw, 14.0f * simDt);
                    }
                }

                bool enemyWasSwinging = isAttackState(enemy.state);
                bool playerWasSwinging = isAttackState(player.state);

                player.update(simDt);
                enemy.update(simDt);

                // ---------------- PHYSICS KNOCKBACK, WALL SLAM & BODY COLLISION ----------------
                auto applyPhysicsAndWallSlam = [&](Fighter& f, glm::vec3& vel, bool isPlayer) {
                    f.position += vel * simDt;
                    float damp = std::exp(-8.5f * simDt);
                    vel *= damp;
                    if (glm::length(vel) < 0.05f) vel = glm::vec3(0.0f);

                    float distFromCenter = glm::length(glm::vec2(f.position.x, f.position.z));
                    if (distFromCenter > 8.35f) {
                        glm::vec3 outward = glm::normalize(glm::vec3(f.position.x, 0.0f, f.position.z));
                        f.position.x = outward.x * 8.35f;
                        f.position.z = outward.z * 8.35f;

                        float impactSpeed = glm::dot(vel, outward);
                        if (impactSpeed > 4.6f && combatLive && f.state != FighterState::Defeated) {
                            float wallDmg = (isPlayer && playerAegisTimer > 0.0f) ? 9.0f : 15.0f;
                            f.health = std::max(0.0f, f.health - wallDmg);
                            f.flashTimer = 0.25f;
                            vel = -outward * 4.8f;
                            hitStopTimer = 0.065f;
                            camShake = std::max(camShake, 0.26f);
                            impactZoom = std::max(impactZoom, 0.65f);
                            crowdExcitement = 1.0f;
                            sound.play(SfxType::HeavyHit, 1.15f);
                            sound.play(SfxType::CrowdCheer, 0.90f);
                            particles.spawnBurst(f.position + glm::vec3(0, 1.2f, 0), { 1.0f, 0.45f, 0.12f }, 30, 7.5f);
                            spawnPopup(f.position + glm::vec3(0, 2.0f, 0),
                                (activeArena.styleId == 0 ? "CAGE SLAM! -" : "WALL SLAM! -") + std::to_string(static_cast<int>(wallDmg)),
                                isPlayer ? ImVec4(1.0f, 0.30f, 0.32f, 1.0f) : ImVec4(1.0f, 0.72f, 0.12f, 1.0f), 1.75f);
                        }
                        else {
                            vel = glm::vec3(0.0f);
                        }
                    }
                    };

                applyPhysicsAndWallSlam(player, playerVel, true);
                applyPhysicsAndWallSlam(enemy, enemyVel, false);

                glm::vec3 sep = player.position - enemy.position;
                sep.y = 0.0f;
                float sepDist = glm::length(sep);
                const float minBodyDist = 1.15f;
                if (sepDist < minBodyDist) {
                    glm::vec3 pushDir = (sepDist > 0.001f) ? (sep / sepDist) : glm::vec3(1.0f, 0.0f, 0.0f);
                    float overlap = (minBodyDist - sepDist) * 0.5f;
                    player.position += pushDir * overlap;
                    enemy.position -= pushDir * overlap;
                }

                // ---------------- HIT RESOLUTION ----------------
                auto handleHit = [&](const Fighter& attacker, Fighter& defender, glm::vec3& defVel,
                    float& defGuard, float& defGuardBrokenT, float atkFuryT,
                    bool defHasAegis, bool defWasSwinging, const HitResult& hr, bool playerAttacked) {
                        if (hr.dodged) {
                            sound.play(SfxType::Dodge, 0.8f);
                            spawnPopup(hr.impactPos + glm::vec3(0, 0.5f, 0), "EVADED!", ImVec4(0.30f, 0.95f, 1.0f, 1.0f), 1.25f);
                            return;
                        }
                        if (!hr.landed) return;

                        bool isOverdrive = (attacker.state == FighterState::SpecialOverdrive);
                        bool isHeavy = (attacker.state == FighterState::HeavyPunch || isOverdrive);
                        bool isKick = (attacker.state == FighterState::Kick);

                        glm::vec3 pushDir = defender.position - attacker.position;
                        pushDir.y = 0.0f;
                        if (glm::length(pushDir) > 0.01f) pushDir = glm::normalize(pushDir);
                        else pushDir = glm::vec3(playerAttacked ? -1.0f : 1.0f, 0.0f, 0.0f);

                        particles.spawnBurst(hr.impactPos, hr.sparkColor, isHeavy ? 32 : 18, isHeavy ? 8.0f : 5.2f);
                        hitLightPos = hr.impactPos;
                        hitLightColor = hr.sparkColor;
                        hitLightPower = isHeavy ? 1.9f : 1.0f;
                        camShake = std::max(camShake, isHeavy ? 0.26f : 0.11f);

                        if (hr.perfectBlocked) {
                            defGuard = std::min(100.0f, defGuard + 18.0f);
                            defVel += pushDir * 2.2f;
                            sound.play(SfxType::PerfectBlock, 1.1f);
                            sound.play(SfxType::CrowdGasp, 0.85f);
                            hitStopTimer = 0.075f;
                            crowdExcitement = std::min(1.0f, crowdExcitement + 0.35f);
                            spawnPopup(hr.impactPos + glm::vec3(0, 0.6f, 0), "PERFECT GUARD!", ImVec4(0.18f, 1.0f, 0.90f, 1.0f), 1.55f);
                        }
                        else if (hr.blocked) {
                            float guardDrain = isOverdrive ? 58.0f : (isHeavy ? 40.0f : (isKick ? 26.0f : 16.0f));
                            if (defHasAegis) guardDrain *= 0.5f;
                            defGuard = std::max(0.0f, defGuard - guardDrain);
                            defVel += pushDir * (isHeavy ? 5.2f : 2.6f);

                            if (defGuard <= 0.0f) {
                                defGuard = 100.0f;
                                defGuardBrokenT = 1.45f;
                                defender.state = FighterState::HitStun;
                                defVel += pushDir * 4.5f;
                                hitStopTimer = 0.095f;
                                camShake = 0.28f;
                                impactZoom = 0.80f;
                                crowdExcitement = 1.0f;
                                sound.play(SfxType::HeavyHit, 1.2f);
                                sound.play(SfxType::CrowdGasp, 1.0f);
                                particles.spawnBurst(hr.impactPos, { 1.0f, 0.25f, 0.85f }, 36, 8.5f);
                                spawnPopup(hr.impactPos + glm::vec3(0, 0.8f, 0), "GUARD BREAK!", ImVec4(1.0f, 0.25f, 0.90f, 1.0f), 1.85f);
                            }
                            else {
                                sound.play(SfxType::Block, 0.95f);
                                hitStopTimer = 0.030f;
                                spawnPopup(hr.impactPos + glm::vec3(0, 0.5f, 0),
                                    "BLOCK -" + std::to_string(static_cast<int>(std::round(hr.damage))),
                                    ImVec4(0.55f, 0.82f, 1.0f, 1.0f), 1.15f);
                            }
                        }
                        else {
                            float bonusDmg = 0.0f;
                            bool isCounter = defWasSwinging;
                            if (isCounter) bonusDmg += hr.damage * 0.25f;
                            if (atkFuryT > 0.0f) bonusDmg += hr.damage * 0.35f;

                            if (bonusDmg > 0.1f) {
                                defender.health = std::max(0.0f, defender.health - bonusDmg);
                            }

                            float totalDmg = hr.damage + bonusDmg;
                            if (defHasAegis && defender.health > 0.0f) {
                                float mitigated = totalDmg * 0.40f;
                                defender.health = std::min(defender.maxHealth, defender.health + mitigated);
                                totalDmg -= mitigated;
                            }

                            float kbForce = isOverdrive ? 12.5f : (isHeavy ? 9.5f : (isKick ? 7.2f : 3.8f));
                            if (isCounter) kbForce *= 1.20f;
                            if (defHasAegis) kbForce *= 0.65f;
                            defVel += pushDir * kbForce;

                            if (isHeavy) {
                                sound.play(SfxType::HeavyHit, 1.1f);
                                hitStopTimer = isOverdrive ? 0.11f : 0.068f;
                                impactZoom = std::max(impactZoom, isOverdrive ? 0.95f : 0.55f);
                                crowdExcitement = std::min(1.0f, crowdExcitement + 0.35f);
                                sound.play(SfxType::CrowdCheer, 0.80f);
                            }
                            else if (isKick) {
                                sound.play(SfxType::KickHit, 1.0f);
                                hitStopTimer = 0.050f;
                                crowdExcitement = std::min(1.0f, crowdExcitement + 0.18f);
                            }
                            else {
                                sound.play(SfxType::LightHit, 0.95f);
                                hitStopTimer = 0.032f;
                                crowdExcitement = std::min(1.0f, crowdExcitement + 0.12f);
                            }

                            if (isCounter) {
                                hitStopTimer = std::max(hitStopTimer, 0.085f);
                                impactZoom = std::max(impactZoom, 0.70f);
                                particles.spawnBurst(hr.impactPos, { 1.0f, 0.88f, 0.18f }, 24, 7.5f);
                                spawnPopup(hr.impactPos + glm::vec3(0, 1.05f, 0), "COUNTER!", ImVec4(1.0f, 0.88f, 0.16f, 1.0f), 1.55f);
                            }

                            if (playerAttacked && player.comboCount >= 3) {
                                sound.play(SfxType::CrowdCheer, 0.95f);
                                crowdExcitement = 1.0f;
                            }

                            std::string dmgStr = "-" + std::to_string(static_cast<int>(std::round(totalDmg)));
                            if (isHeavy || isCounter) dmgStr += "!";
                            if (defHasAegis) dmgStr += " [AEGIS]";
                            ImVec4 col = playerAttacked
                                ? (isHeavy ? ImVec4(1.0f, 0.84f, 0.12f, 1.0f) : ImVec4(0.25f, 1.0f, 0.60f, 1.0f))
                                : (defHasAegis ? ImVec4(0.20f, 0.95f, 0.75f, 1.0f) : ImVec4(1.0f, 0.28f, 0.34f, 1.0f));
                            spawnPopup(hr.impactPos + glm::vec3(0, 0.55f, 0), dmgStr, col, isHeavy ? 1.75f : 1.35f);
                        }
                    };

                if (combatLive) {
                    handleHit(player, enemy, enemyVel, enemyGuard, enemyGuardBrokenTimer,
                        playerFuryTimer, false, enemyWasSwinging, player.checkAttackHit(enemy), true);
                    handleHit(enemy, player, playerVel, playerGuard, playerGuardBrokenTimer,
                        enemyFuryTimer, playerAegisTimer > 0.0f, playerWasSwinging, enemy.checkAttackHit(player), false);
                }

                combatAI.setPlayerHealth(static_cast<int>((player.health / player.maxHealth) * 100.0f));

                // ---------------- ROUND END & BEST-OF-3 MATCH RESOLUTION ----------------
                bool koTriggered = (enemy.health <= 0.0f || player.health <= 0.0f);
                bool timeUp = (roundTimer <= 0.0f);

                if (combatLive && (koTriggered || timeUp)) {
                    roundOver = true;
                    koSlowMoTimer = 1.75f;
                    hitStopTimer = 0.11f;
                    impactZoom = 1.0f;
                    crowdExcitement = 1.0f;

                    bool playerWonRound = koTriggered
                        ? (enemy.health <= 0.0f)
                        : ((player.health / player.maxHealth) >= (enemy.health / enemy.maxHealth));

                    if (playerWonRound) playerRoundsWon++;
                    else                enemyRoundsWon++;

                    sound.play(SfxType::KO, 1.2f);
                    sound.play(SfxType::CrowdCheer, 1.25f);

                    glm::vec3 koPos = (playerWonRound ? enemy.position : player.position) + glm::vec3(0, 1.6f, 0);
                    particles.spawnBurst(koPos, playerWonRound ? glm::vec3(1.0f, 0.85f, 0.15f) : glm::vec3(1.0f, 0.2f, 0.25f), 48, 9.5f);

                    if (playerRoundsWon >= ROUNDS_TO_WIN || enemyRoundsWon >= ROUNDS_TO_WIN) {
                        matchEnded = true;
                        bool wonMatch = (playerRoundsWon >= ROUNDS_TO_WIN);
                        if (wonMatch) sound.play(SfxType::Victory, 0.95f);

                        if (gameMode == GameMode::LevelMode && wonMatch) {
                            highestClearedLevel = std::max(highestClearedLevel, currentLevel);
                            if (currentLevel + 1 >= totalLevels) {
                                levelModeChampion = true;
                                particles.spawnBurst(player.position + glm::vec3(0, 2.2f, 0), { 0.10f, 0.95f, 1.0f }, 50, 10.5f);
                            }
                        }

                        spawnPopup(koPos + glm::vec3(0, 0.5f, 0),
                            (gameMode == GameMode::LevelMode && wonMatch && levelModeChampion) ? "CHAMPION!" : (timeUp ? "TIME UP!" : "K.O.!"),
                            ImVec4(1.0f, 0.88f, 0.14f, 1.0f), 2.5f);

                        combatAI.recordMatchOutcome(wonMatch);
                        std::string ev = wonMatch ? "player_won_fight" : "player_lost_fight";
                        nexus.sendGameplayEvent(ev, combatAI.buildGameStateJson(ev, activeArena.id));
                    }
                    else {
                        roundEndTimer = 2.15f;
                        roundBannerText = (timeUp ? "TIME UP — " : "K.O.!  ")
                            + std::string(playerWonRound ? (player.preset.name + " TAKES ROUND ") : (enemy.preset.name + " TAKES ROUND "))
                            + std::to_string(roundNumber);
                        spawnPopup(koPos + glm::vec3(0, 0.5f, 0), timeUp ? "TIME UP!" : "K.O.!", ImVec4(1.0f, 0.88f, 0.14f, 1.0f), 2.3f);
                    }
                }

                std::string spammed;
                if (combatLive && combatAI.consumeSpamAlert(spammed) && (now - lastCommentTime) > 10.0) {
                    lastCommentTime = now;
                    nexus.sendGameplayEvent("spam_detected",
                        combatAI.buildGameStateJson("player_spamming_" + spammed, activeArena.id));
                }
            }

            if (activePlayerModel.isLoaded()) {
                activePlayerModel.playClip(moveVariantToClipName(player.state, activePlayerMove));
                activePlayerModel.update(simDt);
            }
            if (activeEnemyModel.isLoaded()) {
                activeEnemyModel.playClip(stateToClipName(enemy.state));
                activeEnemyModel.update(simDt);
            }
        }

        // Poll NEXUS AI Responses
        NexusResponse res;
        if (nexus.pollResponse(res)) {
            chatHistory.push_back({ "NEXUS [" + res.emotion + "]", res.dialogue, true });
            if (voiceEnabled && !res.isFallback) voice.speakAsync(res.dialogue, res.voiceStyle);
            if (res.emotion == "irritated") { holoColor = { 1.0f, 0.22f, 0.35f }; holoInstability = 0.78f; }
            else if (res.emotion == "amused") { holoColor = { 0.10f, 0.98f, 0.78f }; holoInstability = 0.20f; }
            else { holoColor = activeArena.primaryColor; holoInstability = 0.15f; }
        }

        // ---------------- SMOOTH CINEMATIC CAMERA ----------------
        glm::vec3 desiredCamPos, desiredCamTarget;
        if (currentScreen == GameScreen::Title) {
            desiredCamPos = { std::sin(t * 0.28f) * 3.8f, 2.35f + std::sin(t * 0.45f) * 0.30f, 7.6f + std::cos(t * 0.25f) * 0.7f };
            desiredCamTarget = { 0.0f, 1.30f, 0.2f };
        }
        else if (currentScreen == GameScreen::ModeSelect) {
            desiredCamPos = { std::sin(t * 0.20f) * 2.2f, 3.20f, 8.8f };
            desiredCamTarget = { 0.0f, 1.60f, -1.0f };
        }
        else if (currentScreen == GameScreen::CharacterSelect) {
            desiredCamPos = { 0.0f, 1.95f, 6.35f };
            desiredCamTarget = { 0.0f, 1.10f, 0.10f };
        }
        else {
            glm::vec3 mid = (player.position + enemy.position) * 0.5f;
            float dist = glm::length(player.position - enemy.position);
            float zoomPull = impactZoom * 1.45f;
            desiredCamPos = mid + glm::vec3(0.0f, std::max(2.6f, 4.1f + dist * 0.18f - zoomPull * 0.45f),
                std::max(4.6f, 6.9f + dist * 0.36f - zoomPull));
            desiredCamTarget = mid + glm::vec3(0.0f, 1.25f, -0.5f);
        }

        float camLerp = 1.0f - std::exp(-7.5f * dt);
        smoothCamPos = glm::mix(smoothCamPos, desiredCamPos, camLerp);
        smoothCamTarget = glm::mix(smoothCamTarget, desiredCamTarget, camLerp);
        glm::vec3 camPos = smoothCamPos;
        if (camShake > 0.0f) {
            camPos.x += std::sin(t * 72.0f) * camShake * 0.30f;
            camPos.y += std::cos(t * 64.0f) * camShake * 0.22f;
        }

        int fbW = 1280, fbH = 720;
        glfwGetFramebufferSize(window, &fbW, &fbH);
        hdrPipe.ensureSize(fbW, fbH);

        // ---------------- PASS 1: 2048x2048 REAL-TIME SHADOW MAP ----------------
        glm::vec3 lightPos = glm::normalize(activeArena.sunDir) * 22.0f;
        glm::mat4 lightView = glm::lookAt(lightPos, glm::vec3(0.0f), glm::vec3(0.0f, 1.0f, 0.0f));
        glm::mat4 lightProj = glm::ortho(-18.0f, 18.0f, -18.0f, 18.0f, 1.0f, 52.0f);
        glm::mat4 lightSpaceMat = lightProj * lightView;

        glBindFramebuffer(GL_FRAMEBUFFER, shadowMap.fbo);
        glViewport(0, 0, ShadowMap::SIZE, ShadowMap::SIZE);
        glClear(GL_DEPTH_BUFFER_BIT);
        glEnable(GL_POLYGON_OFFSET_FILL);
        glPolygonOffset(2.0f, 4.0f);

        glUseProgram(shadowProg);
        glUniformMatrix4fv(glGetUniformLocation(shadowProg, "uLightSpaceMatrix"), 1, GL_FALSE, glm::value_ptr(lightSpaceMat));
        drawThemedArena(shadowProg, meshes, activeArena, holoColor, t, crowdExcitement, false);

        auto renderFighterShadow = [&](const Fighter& f, const SkinnedCharacter& rigged) {
            if (rigged.isLoaded()) {
                glUseProgram(skinnedShadowProg);
                glUniformMatrix4fv(glGetUniformLocation(skinnedShadowProg, "uLightSpaceMatrix"), 1, GL_FALSE, glm::value_ptr(lightSpaceMat));
                rigged.draw(skinnedShadowProg, f.position, f.yaw, f.preset.bulkScale, 0.0f, f.preset.accentColor);
            }
            else {
                glUseProgram(shadowProg);
                glUniformMatrix4fv(glGetUniformLocation(shadowProg, "uLightSpaceMatrix"), 1, GL_FALSE, glm::value_ptr(lightSpaceMat));
                f.draw(shadowProg, meshes, t);
            }
            };

        renderFighterShadow(player, activePlayerModel);
        renderFighterShadow(enemy, activeEnemyModel);
        glDisable(GL_POLYGON_OFFSET_FILL);

        // ---------------- PASS 2: MULTISAMPLED LINEAR HDR 3D SCENE ----------------
        glBindFramebuffer(GL_FRAMEBUFFER, hdrPipe.msaaFbo);
        glViewport(0, 0, fbW, fbH);
        glClearColor(activeArena.fogColor.r, activeArena.fogColor.g, activeArena.fogColor.b, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

        float aspect = static_cast<float>(fbW) / std::max(1, fbH);
        float fovRad = glm::radians(46.0f);
        glm::mat4 view = glm::lookAt(camPos, smoothCamTarget, { 0.0f, 1.0f, 0.0f });
        glm::mat4 proj = glm::perspective(fovRad, aspect, 0.1f, 180.0f);

        glm::vec3 camFwd = glm::normalize(smoothCamTarget - camPos);
        glm::vec3 camRight = glm::normalize(glm::cross(camFwd, glm::vec3(0.0f, 1.0f, 0.0f)));
        glm::vec3 camUp = glm::cross(camRight, camFwd);

        glDepthMask(GL_FALSE);
        glUseProgram(skyProg);
        glUniform3fv(glGetUniformLocation(skyProg, "uCamForward"), 1, glm::value_ptr(camFwd));
        glUniform3fv(glGetUniformLocation(skyProg, "uCamRight"), 1, glm::value_ptr(camRight));
        glUniform3fv(glGetUniformLocation(skyProg, "uCamUp"), 1, glm::value_ptr(camUp));
        glUniform1f(glGetUniformLocation(skyProg, "uAspect"), aspect);
        glUniform1f(glGetUniformLocation(skyProg, "uFovTan"), std::tan(fovRad * 0.5f));
        glUniform1f(glGetUniformLocation(skyProg, "uTime"), t);
        glUniform3fv(glGetUniformLocation(skyProg, "uSkyTop"), 1, glm::value_ptr(activeArena.skyTop));
        glUniform3fv(glGetUniformLocation(skyProg, "uSkyHorizon"), 1, glm::value_ptr(activeArena.skyHorizon));
        glUniform3fv(glGetUniformLocation(skyProg, "uGroundHorizon"), 1, glm::value_ptr(activeArena.groundHorizon));
        glUniform3fv(glGetUniformLocation(skyProg, "uSunDir"), 1, glm::value_ptr(activeArena.sunDir));
        glUniform3fv(glGetUniformLocation(skyProg, "uSunColor"), 1, glm::value_ptr(activeArena.sunColor));
        glUniform1i(glGetUniformLocation(skyProg, "uArenaStyle"), activeArena.styleId);
        glBindVertexArray(meshes.emptyVao);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glDepthMask(GL_TRUE);

        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, shadowMap.depthTex);
        glActiveTexture(GL_TEXTURE0);

        glUseProgram(arenaProg);
        glUniformMatrix4fv(glGetUniformLocation(arenaProg, "uView"), 1, GL_FALSE, glm::value_ptr(view));
        glUniformMatrix4fv(glGetUniformLocation(arenaProg, "uProjection"), 1, GL_FALSE, glm::value_ptr(proj));
        glUniformMatrix4fv(glGetUniformLocation(arenaProg, "uLightSpaceMatrix"), 1, GL_FALSE, glm::value_ptr(lightSpaceMat));
        glUniform1i(glGetUniformLocation(arenaProg, "uShadowMap"), 1);
        glUniform3fv(glGetUniformLocation(arenaProg, "uCameraPos"), 1, glm::value_ptr(camPos));
        glUniform1f(glGetUniformLocation(arenaProg, "uTime"), t);
        glUniform1i(glGetUniformLocation(arenaProg, "uArenaStyle"), activeArena.styleId);
        glUniform3fv(glGetUniformLocation(arenaProg, "uHoloColor"), 1, glm::value_ptr(activeArena.primaryColor));
        glUniform3fv(glGetUniformLocation(arenaProg, "uAccentSecondary"), 1, glm::value_ptr(activeArena.secondaryColor));
        glUniform3fv(glGetUniformLocation(arenaProg, "uFloorDark"), 1, glm::value_ptr(activeArena.floorDark));
        glUniform3fv(glGetUniformLocation(arenaProg, "uFloorLight"), 1, glm::value_ptr(activeArena.floorLight));
        glUniform3fv(glGetUniformLocation(arenaProg, "uFogColor"), 1, glm::value_ptr(activeArena.fogColor));
        glUniform3fv(glGetUniformLocation(arenaProg, "uSkyTop"), 1, glm::value_ptr(activeArena.skyTop));
        glUniform3fv(glGetUniformLocation(arenaProg, "uKeyLightColor"), 1, glm::value_ptr(activeArena.keyLightColor));
        glUniform3fv(glGetUniformLocation(arenaProg, "uSunDir"), 1, glm::value_ptr(activeArena.sunDir));
        glUniform3fv(glGetUniformLocation(arenaProg, "uHitLightPos"), 1, glm::value_ptr(hitLightPos));
        glUniform3fv(glGetUniformLocation(arenaProg, "uHitLightColor"), 1, glm::value_ptr(hitLightColor));
        glUniform1f(glGetUniformLocation(arenaProg, "uHitLightPower"), hitLightPower);

        glUniform1i(glGetUniformLocation(arenaProg, "uDrawShadows"), 1);
        glUniform3fv(glGetUniformLocation(arenaProg, "uPlayerPos"), 1, glm::value_ptr(player.position));
        glUniform3fv(glGetUniformLocation(arenaProg, "uEnemyPos"), 1, glm::value_ptr(enemy.position));

        drawThemedArena(arenaProg, meshes, activeArena, holoColor, t, crowdExcitement, true);

        auto renderFighter = [&](const Fighter& f, const SkinnedCharacter& rigged,
            float furyT, float overclockT, float aegisT, float guardBrokenT) {
                glm::vec3 rim = f.preset.accentColor;
                if (guardBrokenT > 0.0f)      rim = { 1.0f, 0.18f, 0.85f };
                else if (aegisT > 0.0f)       rim = { 0.10f, 1.0f, 0.65f };
                else if (overclockT > 0.0f)   rim = { 0.06f, 0.96f, 1.0f };
                else if (furyT > 0.0f)        rim = { 1.0f, 0.78f, 0.12f };

                if (rigged.isLoaded()) {
                    glUseProgram(skinnedProg);
                    glUniformMatrix4fv(glGetUniformLocation(skinnedProg, "uView"), 1, GL_FALSE, glm::value_ptr(view));
                    glUniformMatrix4fv(glGetUniformLocation(skinnedProg, "uProjection"), 1, GL_FALSE, glm::value_ptr(proj));
                    glUniformMatrix4fv(glGetUniformLocation(skinnedProg, "uLightSpaceMatrix"), 1, GL_FALSE, glm::value_ptr(lightSpaceMat));
                    glUniform1i(glGetUniformLocation(skinnedProg, "uShadowMap"), 1);
                    glUniform3fv(glGetUniformLocation(skinnedProg, "uCameraPos"), 1, glm::value_ptr(camPos));
                    glUniform3fv(glGetUniformLocation(skinnedProg, "uHoloColor"), 1, glm::value_ptr(activeArena.primaryColor));
                    glUniform3fv(glGetUniformLocation(skinnedProg, "uKeyLightColor"), 1, glm::value_ptr(activeArena.keyLightColor));
                    glUniform3fv(glGetUniformLocation(skinnedProg, "uSkyTop"), 1, glm::value_ptr(activeArena.skyTop));
                    glUniform3fv(glGetUniformLocation(skinnedProg, "uFogColor"), 1, glm::value_ptr(activeArena.fogColor));
                    glUniform3fv(glGetUniformLocation(skinnedProg, "uSunDir"), 1, glm::value_ptr(activeArena.sunDir));
                    glUniform3fv(glGetUniformLocation(skinnedProg, "uHitLightPos"), 1, glm::value_ptr(hitLightPos));
                    glUniform3fv(glGetUniformLocation(skinnedProg, "uHitLightColor"), 1, glm::value_ptr(hitLightColor));
                    glUniform1f(glGetUniformLocation(skinnedProg, "uHitLightPower"), hitLightPower);

                    rigged.draw(skinnedProg, f.position, f.yaw, f.preset.bulkScale,
                        f.flashTimer > 0.0f ? 0.7f : 0.0f, rim);
                    glUseProgram(arenaProg);
                }
                else {
                    glUniform1i(glGetUniformLocation(arenaProg, "uDrawShadows"), 0);
                    f.draw(arenaProg, meshes, t);
                }
            };

        renderFighter(enemy, activeEnemyModel, enemyFuryTimer, 0.0f, 0.0f, enemyGuardBrokenTimer);
        renderFighter(player, activePlayerModel, playerFuryTimer, playerOverclockTimer, playerAegisTimer, playerGuardBrokenTimer);

        glUseProgram(arenaProg);
        glUniform1i(glGetUniformLocation(arenaProg, "uDrawShadows"), 0);
        if (currentScreen == GameScreen::Arena) {
            if (arenaOrb.active) drawArenaPowerUp3D(arenaProg, meshes, arenaOrb, t);
            drawShockwaves3D(arenaProg, meshes, shockwaves);
        }
        particles.draw(arenaProg, meshes.sphere);

        glDepthMask(GL_FALSE);
        glUseProgram(holoProg);
        glUniformMatrix4fv(glGetUniformLocation(holoProg, "uView"), 1, GL_FALSE, glm::value_ptr(view));
        glUniformMatrix4fv(glGetUniformLocation(holoProg, "uProjection"), 1, GL_FALSE, glm::value_ptr(proj));
        glUniform3fv(glGetUniformLocation(holoProg, "uCameraPos"), 1, glm::value_ptr(camPos));
        glUniform3fv(glGetUniformLocation(holoProg, "uHoloColor"), 1, glm::value_ptr(holoColor * 1.45f));
        glUniform1f(glGetUniformLocation(holoProg, "uTime"), t);
        glUniform1f(glGetUniformLocation(holoProg, "uInstability"), holoInstability);
        drawSculptedNexusHologram(holoProg, meshes, t);
        glDepthMask(GL_TRUE);

        // ---------------- PASS 3 & 4: MSAA RESOLVE + HDR BLOOM ----------------
        glBindFramebuffer(GL_READ_FRAMEBUFFER, hdrPipe.msaaFbo);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, hdrPipe.hdrFbo);
        glBlitFramebuffer(0, 0, fbW, fbH, 0, 0, fbW, fbH, GL_COLOR_BUFFER_BIT, GL_NEAREST);

        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, fbW, fbH);
        glDisable(GL_DEPTH_TEST);
        glUseProgram(postProg);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, hdrPipe.hdrColorTex);
        glUniform1i(glGetUniformLocation(postProg, "uHdrScene"), 0);
        glUniform2f(glGetUniformLocation(postProg, "uTexelSize"), 1.0f / std::max(1, fbW), 1.0f / std::max(1, fbH));
        glBindVertexArray(meshes.emptyVao);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glEnable(GL_DEPTH_TEST);

        // ---------------- PASS 5: CUSTOM FIGHT-BANNER UI ----------------
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();

        float wF = static_cast<float>(fbW);
        float hF = static_cast<float>(fbH);
        const auto& pGrad = fighterGradients[selectedPlayerIdx % fighterGradients.size()];
        const auto& eGrad = enemyGradients[selectedEnemyIdx % enemyGradients.size()];
        SignatureInfo activeSig = getFighterSignature(playableRoster[selectedPlayerIdx].name);

        if (currentScreen == GameScreen::Arena) {
            ImDrawList* fg = ImGui::GetForegroundDrawList();
            ImFont* font = ImGui::GetFont();
            float baseFontSize = ImGui::GetFontSize();
            glm::mat4 vp = proj * view;

            if (arenaOrb.active) {
                glm::vec4 clip = vp * glm::vec4(arenaOrb.pos + glm::vec3(0, 2.0f, 0), 1.0f);
                if (clip.w > 0.05f) {
                    glm::vec3 ndc = glm::vec3(clip) / clip.w;
                    float sx = (ndc.x * 0.5f + 0.5f) * wF;
                    float sy = (1.0f - (ndc.y * 0.5f + 0.5f)) * hF;
                    std::string lbl = powerUpLabel(arenaOrb.type);
                    ImVec2 sz = calcTextScaled(0.95f, lbl);
                    glm::vec3 oc = powerUpColor(arenaOrb.type);
                    fg->AddRectFilled(ImVec2(sx - sz.x * 0.5f - 8, sy - sz.y * 0.5f - 3),
                        ImVec2(sx + sz.x * 0.5f + 8, sy + sz.y * 0.5f + 3),
                        IM_COL32(8, 10, 22, 200), 6.0f);
                    fg->AddRect(ImVec2(sx - sz.x * 0.5f - 8, sy - sz.y * 0.5f - 3),
                        ImVec2(sx + sz.x * 0.5f + 8, sy + sz.y * 0.5f + 3),
                        toCol32(oc, 0.95f), 6.0f, 0, 1.4f);
                    drawTextScaled(fg, 0.95f, { sx - sz.x * 0.5f, sy - sz.y * 0.5f }, toCol32(oc, 1.0f), lbl, false);
                }
            }

            for (const auto& pop : popups) {
                glm::vec4 clip = vp * glm::vec4(pop.worldPos, 1.0f);
                if (clip.w <= 0.05f) continue;
                glm::vec3 ndc = glm::vec3(clip) / clip.w;
                float sx = (ndc.x * 0.5f + 0.5f) * wF;
                float sy = (1.0f - (ndc.y * 0.5f + 0.5f)) * hF;
                float alpha = std::clamp(pop.life / pop.maxLife, 0.0f, 1.0f);
                float fSize = baseFontSize * pop.scale;
                ImVec2 sz = font->CalcTextSizeA(fSize, FLT_MAX, 0.0f, pop.text.c_str());

                ImVec2 pos(sx - sz.x * 0.5f, sy - sz.y * 0.5f);
                ImU32 shadowCol = IM_COL32(0, 0, 0, static_cast<int>(alpha * 220));
                ImU32 textCol = ImGui::ColorConvertFloat4ToU32(
                    ImVec4(pop.color.x, pop.color.y, pop.color.z, alpha));
                fg->AddText(font, fSize, ImVec2(pos.x + 2, pos.y + 2), shadowCol, pop.text.c_str());
                fg->AddText(font, fSize, pos, textCol, pop.text.c_str());
            }

            if (roundIntroTimer > 0.0f) {
                bool showFight = (roundIntroTimer <= 0.45f);
                std::string bigTxt = showFight ? "FIGHT!" : ("ROUND " + std::to_string(roundNumber));
                std::string subTxt = showFight ? "" : "READY...";
                float bScale = showFight ? 3.8f : 3.0f;
                ImVec2 bSz = calcTextScaled(bScale, bigTxt);
                ImVec2 bc(wF * 0.5f, hF * 0.38f);

                drawSlantedPanel(fg, ImVec2(bc.x - 240, bc.y - 52), ImVec2(bc.x + 240, bc.y + 52), 22.0f,
                    showFight ? glm::vec3(1.0f, 0.78f, 0.12f) : activeArena.primaryColor,
                    activeArena.secondaryColor, 0.80f, 2.4f, showFight);
                drawTextScaled(fg, bScale, { bc.x - bSz.x * 0.5f, bc.y - bSz.y * 0.5f - (subTxt.empty() ? 0.0f : 10.0f) },
                    showFight ? IM_COL32(255, 232, 75, 255) : IM_COL32(255, 255, 255, 255), bigTxt);
                if (!subTxt.empty()) {
                    ImVec2 sSz = calcTextScaled(1.15f, subTxt);
                    drawTextScaled(fg, 1.15f, { bc.x - sSz.x * 0.5f, bc.y + 22.0f }, IM_COL32(120, 240, 255, 255), subTxt);
                }
            }
            else if (roundOver && !matchEnded && !roundBannerText.empty()) {
                ImVec2 bSz = calcTextScaled(1.65f, roundBannerText);
                ImVec2 bc(wF * 0.5f, hF * 0.38f);
                drawSlantedPanel(fg, ImVec2(bc.x - bSz.x * 0.5f - 48, bc.y - 38),
                    ImVec2(bc.x + bSz.x * 0.5f + 48, bc.y + 38), 18.0f,
                    { 1.0f, 0.78f, 0.14f }, activeArena.primaryColor, 0.88f, 2.2f, true);
                drawTextScaled(fg, 1.65f, { bc.x - bSz.x * 0.5f, bc.y - bSz.y * 0.5f },
                    IM_COL32(255, 240, 120, 255), roundBannerText);
            }
        }

        // =====================================================================
        // SCREEN 1: CREATIVE CINEMATIC START SCREEN
        // =====================================================================
        if (currentScreen == GameScreen::Title) {
            ImGui::SetNextWindowPos(ImVec2(0, 0), ImGuiCond_Always);
            ImGui::SetNextWindowSize(ImVec2(wF, hF), ImGuiCond_Always);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
            ImGui::Begin("##TitleCanvas", nullptr,
                ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoBackground |
                ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings);

            ImDrawList* dl = ImGui::GetWindowDrawList();
            float wave = 0.5f + 0.5f * std::sin(t * 2.2f);
            float pulse = 0.5f + 0.5f * std::sin(t * 4.5f);

            dl->AddRectFilledMultiColor(ImVec2(0, 0), ImVec2(wF, hF * 0.34f),
                IM_COL32(10, 14, 34, 215), IM_COL32(34, 8, 44, 215),
                IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 0));
            dl->AddRectFilledMultiColor(ImVec2(0, hF * 0.62f), ImVec2(wF, hF),
                IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 0),
                IM_COL32(28, 8, 44, 235), IM_COL32(6, 16, 40, 235));

            for (int i = 0; i < 6; ++i) {
                float speed = 0.14f + i * 0.03f;
                float u = std::fmod(t * speed + i * 0.19f, 1.4f) - 0.2f;
                float x = u * wF;
                ImU32 sc = (i % 2 == 0) ? toCol32(activeArena.primaryColor, 0.12f)
                    : toCol32(activeArena.secondaryColor, 0.12f);
                dl->AddQuadFilled(ImVec2(x, 0), ImVec2(x + 36, 0),
                    ImVec2(x - 160, hF * 0.30f), ImVec2(x - 196, hF * 0.30f), sc);
            }

            ImU32 railL = toCol32({ 0.04f, 0.92f, 1.00f }, 0.95f);
            ImU32 railM = toCol32({ 1.00f, 0.20f, 0.68f }, 0.95f);
            ImU32 railR = toCol32({ 1.00f, 0.78f, 0.12f }, 0.95f);
            dl->AddRectFilledMultiColor(ImVec2(0, 0), ImVec2(wF * 0.5f, 4), railL, railM, railM, railL);
            dl->AddRectFilledMultiColor(ImVec2(wF * 0.5f, 0), ImVec2(wF, 4), railM, railR, railR, railM);
            dl->AddRectFilledMultiColor(ImVec2(0, hF - 4), ImVec2(wF * 0.5f, hF), railR, railM, railM, railR);
            dl->AddRectFilledMultiColor(ImVec2(wF * 0.5f, hF - 4), ImVec2(wF, hF), railM, railL, railL, railM);

            drawTextScaled(dl, 0.82f, { 26, 18 }, toCol32({ 0.25f, 0.95f, 1.0f }, 0.92f), "NEXUS COMBAT SYSTEM // ONLINE");
            drawTextScaled(dl, 0.78f, { 26, 38 }, IM_COL32(215, 225, 245, 190),
                "ARENA: " + activeArena.name + "   |   FREE MODE & LEVEL GAUNTLET");

            if (drawSlantedCardButton("##TitleExit", ImVec2(wF - 148.0f, 16.0f), ImVec2(124.0f, 34.0f), 8.0f,
                "EXIT [ESC]", "", "", { 0.92f, 0.16f, 0.28f }, { 0.52f, 0.05f, 0.18f },
                false, true, 0.86f)) {
                glfwSetWindowShouldClose(window, true);
            }

            ImVec2 logoC(wF * 0.5f, 114.0f);
            for (int seg = 0; seg < 6; ++seg) {
                float a0 = t * 0.55f + seg * (6.28318f / 6.0f);
                dl->PathArcTo(logoC, 96.0f, a0, a0 + 0.62f, 14);
                dl->PathStroke(toCol32(activeArena.primaryColor, 0.42f), 0, 2.5f);

                float b0 = -t * 0.85f + seg * (6.28318f / 6.0f);
                dl->PathArcTo(logoC, 76.0f, b0, b0 + 0.48f, 12);
                dl->PathStroke(toCol32(activeArena.secondaryColor, 0.55f), 0, 2.0f);
            }

            drawSlantedPanel(dl, ImVec2(logoC.x - 320, logoC.y - 54), ImVec2(logoC.x + 320, logoC.y + 54), 22.0f,
                { 0.08f, 0.86f, 1.00f }, { 0.96f, 0.18f, 0.64f }, 0.62f, 2.0f, false);

            const std::string titleTxt = "NEURAL ARENA";
            float titleScale = 3.15f;
            ImVec2 tSz = calcTextScaled(titleScale, titleTxt);
            ImVec2 tPos(logoC.x - tSz.x * 0.5f, logoC.y - tSz.y * 0.5f - 12.0f);
            float glitchX = 3.0f + std::sin(t * 7.0f) * 1.4f;
            drawTextScaled(dl, titleScale, { tPos.x - glitchX, tPos.y }, IM_COL32(0, 235, 255, 165), titleTxt, false);
            drawTextScaled(dl, titleScale, { tPos.x + glitchX, tPos.y }, IM_COL32(255, 40, 155, 165), titleTxt, false);
            drawTextScaled(dl, titleScale, tPos, IM_COL32(255, 255, 255, 255), titleTxt, true);

            float sweepX = logoC.x - 240.0f + std::fmod(t * 210.0f, 480.0f);
            dl->AddLine(ImVec2(logoC.x - 250, logoC.y + 24), ImVec2(logoC.x + 250, logoC.y + 24),
                IM_COL32(255, 255, 255, 85), 1.5f);
            dl->AddLine(ImVec2(std::max(logoC.x - 250, sweepX - 55), logoC.y + 24),
                ImVec2(std::min(logoC.x + 250, sweepX + 55), logoC.y + 24),
                IM_COL32(90, 245, 255, 255), 3.2f);

            const std::string subTxt = "THE FIGHT IS YOURS.   THE ARENA IS MINE.";
            ImVec2 sSz = calcTextScaled(1.00f, subTxt);
            drawTextScaled(dl, 1.00f, { logoC.x - sSz.x * 0.5f, logoC.y + 30.0f },
                IM_COL32(255, 224, 96, 250), subTxt);

            drawTextScaled(dl, 0.85f, { 42, hF * 0.52f }, toCol32(eGrad.first, 0.95f), "CHALLENGER");
            drawTextScaled(dl, 1.35f, { 42, hF * 0.52f + 18 }, IM_COL32(255, 255, 255, 235), opponentRoster[selectedEnemyIdx].name);

            ImVec2 rTagSz = calcTextScaled(0.85f, "YOUR FIGHTER");
            ImVec2 rNameSz = calcTextScaled(1.35f, playableRoster[selectedPlayerIdx].name);
            drawTextScaled(dl, 0.85f, { wF - 42 - rTagSz.x, hF * 0.52f }, toCol32(pGrad.first, 0.95f), "YOUR FIGHTER");
            drawTextScaled(dl, 1.35f, { wF - 42 - rNameSz.x, hF * 0.52f + 18 }, IM_COL32(255, 255, 255, 235), playableRoster[selectedPlayerIdx].name);

            float startW = std::min(560.0f, wF * 0.48f);
            float startH = 72.0f;
            ImVec2 startP0(wF * 0.5f - startW * 0.5f, hF - 176.0f);

            glm::vec3 btnA = glm::mix(glm::vec3(0.02f, 0.88f, 1.00f), glm::vec3(0.10f, 0.98f, 0.54f), wave);
            glm::vec3 btnB = glm::mix(glm::vec3(0.68f, 0.16f, 1.00f), glm::vec3(1.00f, 0.18f, 0.62f), wave);

            float auraPad = 5.0f + pulse * 7.0f;
            dl->AddQuad(ImVec2(startP0.x + 18 - auraPad, startP0.y - auraPad),
                ImVec2(startP0.x + startW + 18 + auraPad, startP0.y - auraPad),
                ImVec2(startP0.x + startW - 18 + auraPad, startP0.y + startH + auraPad),
                ImVec2(startP0.x - 18 - auraPad, startP0.y + startH + auraPad),
                toCol32(btnA, 0.55f * (1.0f - pulse * 0.5f)), 2.5f);

            if (drawSlantedCardButton("##CreativeStartBtn", startP0, ImVec2(startW, startH), 18.0f,
                "PRESS  [ ENTER ]  TO PLAY",
                "SELECT FREE MODE OR LEVEL GAUNTLET", "",
                btnA, btnB, true, true, 1.48f)) {
                sound.play(SfxType::UiClick);
                currentScreen = GameScreen::ModeSelect;
            }

            for (int c = 0; c < 3; ++c) {
                float cf = std::fmod(t * 2.6f - c * 0.25f, 1.0f);
                if (cf < 0.0f) cf += 1.0f;
                int a = static_cast<int>(255 * std::sin(cf * 3.14159f));
                float off = 32.0f + c * 18.0f;
                drawTextScaled(dl, 1.3f, { startP0.x - off - 18, startP0.y + 20 }, IM_COL32(90, 245, 255, a), ">", false);
                drawTextScaled(dl, 1.3f, { startP0.x + startW + off + 6, startP0.y + 20 }, IM_COL32(255, 95, 195, a), "<", false);
            }

            float pillGap = 14.0f;
            float pillW = std::min(165.0f, (wF - 140.0f) * 0.24f);
            float totalPillW = pillW * static_cast<float>(arenaThemes.size()) + pillGap * (arenaThemes.size() - 1);
            float pillStartX = wF * 0.5f - totalPillW * 0.5f;
            float pillY = hF - 74.0f;

            drawTextScaled(dl, 0.78f, { wF * 0.5f - 95.0f, pillY - 22.0f },
                IM_COL32(210, 224, 245, 210), "LIVE 3D BACKDROP PREVIEW");

            for (int i = 0; i < static_cast<int>(arenaThemes.size()); ++i) {
                const auto& a = arenaThemes[i];
                ImVec2 ap(pillStartX + i * (pillW + pillGap), pillY);
                if (drawSlantedCardButton(("##title_arena_" + std::to_string(i)).c_str(),
                    ap, ImVec2(pillW, 42.0f), 10.0f,
                    shortArenaLabel(a), "", "",
                    a.primaryColor, a.secondaryColor,
                    i == selectedArenaIdx, true, 0.94f)) {
                    selectedArenaIdx = i;
                    sound.play(SfxType::UiClick);
                }
            }

            ImGui::End();
            ImGui::PopStyleVar();
        }

        // =====================================================================
        // SCREEN 2: GAME MODE SELECT (FREE MODE vs. LEVEL MODE GAUNTLET)
        // =====================================================================
        else if (currentScreen == GameScreen::ModeSelect) {
            ImGui::SetNextWindowPos(ImVec2(0, 0), ImGuiCond_Always);
            ImGui::SetNextWindowSize(ImVec2(wF, hF), ImGuiCond_Always);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
            ImGui::Begin("##ModeSelectCanvas", nullptr,
                ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoBackground |
                ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings);

            ImDrawList* dl = ImGui::GetWindowDrawList();

            dl->AddRectFilledMultiColor(ImVec2(0, 0), ImVec2(wF, hF),
                IM_COL32(6, 10, 26, 175), IM_COL32(22, 8, 34, 175),
                IM_COL32(10, 6, 24, 210), IM_COL32(6, 12, 28, 210));

            dl->AddRectFilledMultiColor(ImVec2(0, 0), ImVec2(wF, 4),
                toCol32({ 0.04f, 0.90f, 1.00f }, 0.95f), toCol32({ 1.00f, 0.62f, 0.10f }, 0.95f),
                toCol32({ 1.00f, 0.62f, 0.10f }, 0.95f), toCol32({ 0.04f, 0.90f, 1.00f }, 0.95f));

            const std::string hdrTxt = "SELECT GAME MODE";
            ImVec2 hdrSz = calcTextScaled(2.25f, hdrTxt);
            drawTextScaled(dl, 2.25f, { wF * 0.5f - hdrSz.x * 0.5f, 54.0f }, IM_COL32(255, 255, 255, 255), hdrTxt);

            const std::string subTxt = "BEST-OF-3 ROUNDS  |  UNIQUE SIGNATURE OVERDRIVES  |  360° MOVEMENT";
            ImVec2 subSz = calcTextScaled(0.92f, subTxt);
            drawTextScaled(dl, 0.92f, { wF * 0.5f - subSz.x * 0.5f, 106.0f }, IM_COL32(190, 220, 250, 225), subTxt);

            float cardW = std::min(520.0f, (wF - 140.0f) * 0.45f);
            float cardH = std::min(410.0f, hF - 290.0f);
            float gap = 56.0f;
            float startX = wF * 0.5f - cardW - gap * 0.5f;
            float cardY = 152.0f;

            std::vector<std::string> freeBullets = {
                "Pick ANY Playable Fighter & ANY Opponent",
                "Unique Signature Overdrive for each Fighter",
                "Best-of-3 Rounds with Power-Ups & Wall Slams",
                "Full NEXUS Quick-Chat & Live Crowd"
            };
            if (drawModeShowcaseCard("##ModeFreeCard",
                ImVec2(startX, cardY), ImVec2(cardW, cardH), 16.0f,
                "MODE 01  //  OPEN VERSUS",
                "FREE MODE",
                "Custom 1v1 Fight Card — Zero Limits",
                freeBullets,
                "ENTER FREE MODE  [ KEY 1 ]",
                { 0.04f, 0.86f, 1.00f }, { 0.14f, 0.34f, 0.96f },
                modeHighlightIdx == 0)) {
                enterMode(GameMode::FreeMode);
            }
            if (ImGui::IsItemHovered()) modeHighlightIdx = 0;

            std::string progressTag = (highestClearedLevel >= 0)
                ? ("MODE 02  //  LEVEL " + std::to_string(std::min(currentLevel + 1, totalLevels)) + " OF " + std::to_string(totalLevels))
                : ("MODE 02  //  " + std::to_string(totalLevels) + "-STAGE GAUNTLET");
            std::vector<std::string> levelBullets = {
                "Choose ONE Fighter for the Championship Run",
                "Defeat all " + std::to_string(totalLevels) + " Opponents Level-by-Level",
                "Battle across MMA Cage, Jungle, Streets & Field",
                "Escalating AI Challenge to the Final Boss"
            };
            if (drawModeShowcaseCard("##ModeLevelCard",
                ImVec2(startX + cardW + gap, cardY), ImVec2(cardW, cardH), -16.0f,
                progressTag,
                "LEVEL MODE",
                "Beat Every Challenger to Become Champion",
                levelBullets,
                (highestClearedLevel >= 0 && !levelModeChampion)
                ? ("CONTINUE LEVEL " + std::to_string(currentLevel + 1) + "  [ KEY 2 ]")
                : "START LEVEL GAUNTLET  [ KEY 2 ]",
                { 1.00f, 0.68f, 0.10f }, { 0.96f, 0.18f, 0.32f },
                modeHighlightIdx == 1)) {
                enterMode(GameMode::LevelMode);
            }
            if (ImGui::IsItemHovered()) modeHighlightIdx = 1;

            if (drawSlantedCardButton("##ModeBackBtn",
                ImVec2(wF * 0.5f - 100.0f, hF - 82.0f), ImVec2(200.0f, 40.0f), 10.0f,
                "BACK TO TITLE  [ESC]", "", "",
                { 0.50f, 0.58f, 0.80f }, { 0.22f, 0.26f, 0.42f }, false, true, 0.88f)) {
                sound.play(SfxType::UiClick);
                currentScreen = GameScreen::Title;
            }

            const std::string hint = "USE  [ <- / -> ]  +  [ ENTER ]   OR CLICK A MODE CARD";
            ImVec2 hSz = calcTextScaled(0.80f, hint);
            drawTextScaled(dl, 0.80f, { wF * 0.5f - hSz.x * 0.5f, hF - 32.0f }, IM_COL32(180, 198, 230, 190), hint);

            ImGui::End();
            ImGui::PopStyleVar();
        }

        // =====================================================================
        // SCREEN 3: FIGHT-BANNER CHARACTER & ARENA / LEVEL LADDER SELECT
        // =====================================================================
        else if (currentScreen == GameScreen::CharacterSelect) {
            ImGui::SetNextWindowPos(ImVec2(0, 0), ImGuiCond_Always);
            ImGui::SetNextWindowSize(ImVec2(wF, hF), ImGuiCond_Always);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
            ImGui::Begin("##FightBannerSelect", nullptr,
                ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoBackground |
                ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings);

            ImDrawList* dl = ImGui::GetWindowDrawList();
            const auto& opp = opponentRoster[selectedEnemyIdx];
            const auto& plr = playableRoster[selectedPlayerIdx];
            bool isLevelMode = (gameMode == GameMode::LevelMode);
            bool runLockedFighter = (isLevelMode && highestClearedLevel >= 0);

            dl->AddRectFilledMultiColor(ImVec2(0, 0), ImVec2(wF, 195.0f),
                IM_COL32(6, 8, 18, 210), IM_COL32(6, 8, 18, 210),
                IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 0));
            dl->AddRectFilledMultiColor(ImVec2(0, hF - 230.0f), ImVec2(wF, hF),
                IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 0),
                IM_COL32(6, 8, 18, 230), IM_COL32(6, 8, 18, 230));

            float wingW = wF * 0.425f;
            float wingH = 132.0f;
            float topY = 14.0f;

            ImVec2 lP0(24.0f, topY);
            ImVec2 lP1(24.0f + wingW, topY + wingH);
            drawSlantedPanel(dl, lP0, lP1, 14.0f, eGrad.first, eGrad.second, 0.88f, 2.2f, false);

            std::string leftTag = isLevelMode
                ? ("LEVEL " + std::to_string(currentLevel + 1) + " / " + std::to_string(totalLevels) + "  //  STAGE OPPONENT")
                : "OPPONENT  //  LEFT CORNER";
            drawTextScaled(dl, 0.80f, { lP0.x + 24.0f, lP0.y + 10.0f }, toCol32(eGrad.first, 1.0f), leftTag);
            drawTextScaled(dl, 1.60f, { lP0.x + 24.0f, lP0.y + 28.0f }, IM_COL32(255, 255, 255, 255), opp.name);
            drawTextScaled(dl, 0.84f, { lP0.x + 24.0f, lP0.y + 62.0f }, IM_COL32(220, 230, 248, 230), opp.role);

            float lBarW = (wingW - 76.0f) * 0.33f;
            float statY = lP0.y + 92.0f;
            drawTextScaled(dl, 0.72f, { lP0.x + 24.0f, statY }, IM_COL32(255, 130, 140, 255),
                "HP " + std::to_string(static_cast<int>(opp.maxHp)));
            drawSegmentedBar(dl, { lP0.x + 24.0f, statY + 16.0f }, lBarW, 11.0f,
                opp.maxHp / 450.0f, { 1.0f, 0.24f, 0.30f }, { 1.0f, 0.56f, 0.20f }, 10, false, 3.0f);

            drawTextScaled(dl, 0.72f, { lP0.x + 36.0f + lBarW, statY }, IM_COL32(255, 185, 95, 255),
                "PWR " + std::to_string(static_cast<int>(opp.damageMult * 100)) + "%");
            drawSegmentedBar(dl, { lP0.x + 36.0f + lBarW, statY + 16.0f }, lBarW, 11.0f,
                opp.damageMult / 1.4f, { 1.0f, 0.54f, 0.14f }, { 1.0f, 0.86f, 0.22f }, 10, false, 3.0f);

            drawTextScaled(dl, 0.72f, { lP0.x + 48.0f + lBarW * 2.0f, statY }, IM_COL32(130, 220, 255, 255),
                "SPD " + std::to_string(static_cast<int>(opp.moveSpeed * 10)));
            drawSegmentedBar(dl, { lP0.x + 48.0f + lBarW * 2.0f, statY + 16.0f }, lBarW, 11.0f,
                opp.moveSpeed / 7.0f, { 0.16f, 0.78f, 1.0f }, { 0.42f, 0.96f, 1.0f }, 10, false, 3.0f);

            ImVec2 rP0(wF - 24.0f - wingW, topY);
            ImVec2 rP1(wF - 24.0f, topY + wingH);
            drawSlantedPanel(dl, rP0, rP1, -14.0f, pGrad.first, pGrad.second, 0.88f, 2.2f, false);

            std::string rTag = isLevelMode
                ? (runLockedFighter ? "YOUR CHAMPION  //  LOCKED FOR RUN" : "YOUR CHAMPION  //  LEVEL MODE")
                : (activePlayerModel.isLoaded() ? "YOUR FIGHTER  //  RIGHT CORNER  [3D RIG]" : "YOUR FIGHTER  //  RIGHT CORNER");
            ImVec2 rTagSz = calcTextScaled(0.80f, rTag);
            drawTextScaled(dl, 0.80f, { rP1.x - 24.0f - rTagSz.x, rP0.y + 10.0f }, toCol32(pGrad.first, 1.0f), rTag);

            ImVec2 rNameSz = calcTextScaled(1.60f, plr.name);
            drawTextScaled(dl, 1.60f, { rP1.x - 24.0f - rNameSz.x, rP0.y + 28.0f }, IM_COL32(255, 255, 255, 255), plr.name);

            std::string sigLine = "[U] " + activeSig.name + " — " + activeSig.shortDesc;
            ImVec2 rSubSz = calcTextScaled(0.78f, sigLine);
            drawTextScaled(dl, 0.78f, { rP1.x - 24.0f - rSubSz.x, rP0.y + 62.0f }, toCol32(activeSig.color, 1.0f), sigLine);

            float rBarW = (wingW - 88.0f) * 0.25f;
            float rStartX = rP0.x + 28.0f;
            drawTextScaled(dl, 0.72f, { rStartX, statY }, IM_COL32(90, 255, 165, 255),
                "HP " + std::to_string(static_cast<int>(plr.maxHp)));
            drawSegmentedBar(dl, { rStartX, statY + 16.0f }, rBarW, 11.0f,
                plr.maxHp / 450.0f, { 0.10f, 0.88f, 0.48f }, { 0.35f, 1.0f, 0.74f }, 8, false, -3.0f);

            drawTextScaled(dl, 0.72f, { rStartX + rBarW + 10.0f, statY }, IM_COL32(255, 185, 85, 255),
                "PWR " + std::to_string(static_cast<int>(plr.damageMult * 100)) + "%");
            drawSegmentedBar(dl, { rStartX + rBarW + 10.0f, statY + 16.0f }, rBarW, 11.0f,
                plr.damageMult / 1.4f, { 1.0f, 0.48f, 0.14f }, { 1.0f, 0.86f, 0.22f }, 8, false, -3.0f);

            drawTextScaled(dl, 0.72f, { rStartX + (rBarW + 10.0f) * 2.0f, statY }, IM_COL32(100, 230, 255, 255),
                "SPD " + std::to_string(static_cast<int>(plr.moveSpeed * 10)));
            drawSegmentedBar(dl, { rStartX + (rBarW + 10.0f) * 2.0f, statY + 16.0f }, rBarW, 11.0f,
                plr.moveSpeed / 7.0f, { 0.06f, 0.82f, 1.0f }, { 0.42f, 0.96f, 1.0f }, 8, false, -3.0f);

            drawTextScaled(dl, 0.72f, { rStartX + (rBarW + 10.0f) * 3.0f, statY }, IM_COL32(210, 145, 255, 255),
                "GRD " + std::to_string(static_cast<int>(plr.blockMitigation * 100)) + "%");
            drawSegmentedBar(dl, { rStartX + (rBarW + 10.0f) * 3.0f, statY + 16.0f }, rBarW, 11.0f,
                plr.blockMitigation, { 0.68f, 0.28f, 1.0f }, { 0.96f, 0.42f, 1.0f }, 8, false, -3.0f);

            drawVsEmblem(dl, ImVec2(wF * 0.5f, topY + wingH * 0.5f), t, eGrad.first, pGrad.first);

            float aY = topY + wingH + 14.0f;
            if (!isLevelMode) {
                float aGap = 10.0f;
                float aPillW = std::min(138.0f, (wF * 0.46f) * 0.25f);
                float aTotalW = aPillW * static_cast<float>(arenaThemes.size()) + aGap * (arenaThemes.size() - 1);
                float aStartX = wF * 0.5f - aTotalW * 0.5f;

                for (int i = 0; i < static_cast<int>(arenaThemes.size()); ++i) {
                    const auto& a = arenaThemes[i];
                    if (drawSlantedCardButton(("##sel_arena_" + std::to_string(i)).c_str(),
                        ImVec2(aStartX + i * (aPillW + aGap), aY), ImVec2(aPillW, 34.0f), 8.0f,
                        shortArenaLabel(a), "", "",
                        a.primaryColor, a.secondaryColor,
                        i == selectedArenaIdx, true, 0.86f)) {
                        selectedArenaIdx = i;
                        sound.play(SfxType::UiClick);
                    }
                }
            }
            else {
                std::string stageBanner = "LEVEL MODE GAUNTLET   |   STAGE " + std::to_string(currentLevel + 1)
                    + " ARENA: " + activeArena.name;
                float bW = std::min(540.0f, wF * 0.46f);
                drawSlantedPanel(dl, ImVec2(wF * 0.5f - bW * 0.5f, aY), ImVec2(wF * 0.5f + bW * 0.5f, aY + 34.0f),
                    10.0f, activeArena.primaryColor, activeArena.secondaryColor, 0.86f, 1.6f, false);
                ImVec2 sbSz = calcTextScaled(0.88f, stageBanner);
                drawTextScaled(dl, 0.88f, { wF * 0.5f - sbSz.x * 0.5f, aY + 8.0f },
                    IM_COL32(255, 240, 175, 255), stageBanner);
            }

            float dockH = 178.0f;
            float dockY = hF - dockH - 16.0f;
            float sideDockW = wF * 0.40f;
            float centerX = wF * 0.5f;

            ImVec2 oppDockP0(24.0f, dockY);
            ImVec2 oppDockP1(24.0f + sideDockW, dockY + dockH);
            drawSlantedPanel(dl, oppDockP0, oppDockP1, 10.0f, eGrad.first, eGrad.second, 0.78f, 1.6f, false);
            drawTextScaled(dl, 0.84f, { oppDockP0.x + 20.0f, oppDockP0.y + 8.0f },
                toCol32(eGrad.first, 1.0f),
                isLevelMode ? "LEVEL LADDER  [BEAT ALL STAGES]" : "CHOOSE OPPONENT  [LEFT]");

            int oppCols = 2;
            int oppRows = (totalLevels + oppCols - 1) / oppCols;
            float oGapX = 12.0f, oGapY = 8.0f;
            float oCardW = (sideDockW - 44.0f - oGapX * (oppCols - 1)) / oppCols;
            float oCardH = (dockH - 42.0f - oGapY * (oppRows - 1)) / std::max(1, oppRows);

            for (int i = 0; i < totalLevels; ++i) {
                const auto& e = opponentRoster[i];
                const auto& g = enemyGradients[i % enemyGradients.size()];
                int row = i / oppCols;
                int col = i % oppCols;
                ImVec2 cp(oppDockP0.x + 22.0f + col * (oCardW + oGapX),
                    oppDockP0.y + 32.0f + row * (oCardH + oGapY));

                if (!isLevelMode) {
                    std::string label = e.name + "  [" + std::to_string(static_cast<int>(e.maxHp)) + "]";
                    if (drawSlantedCardButton(("##opp_card_" + std::to_string(i)).c_str(),
                        cp, ImVec2(oCardW, oCardH), 7.0f,
                        label, "", "", g.first, g.second,
                        i == selectedEnemyIdx, false, 0.86f)) {
                        selectedEnemyIdx = i;
                        sound.play(SfxType::UiClick);
                    }
                }
                else {
                    bool cleared = (i <= highestClearedLevel);
                    bool active = (i == currentLevel);
                    bool locked = (i > highestClearedLevel + 1);
                    std::string status = cleared ? "DONE" : (active ? "NEXT" : "LOCK");
                    std::string label = "L" + std::to_string(i + 1) + " " + e.name + " [" + status + "]";
                    glm::vec3 cA = cleared ? glm::vec3(0.10f, 0.88f, 0.46f) : g.first;
                    glm::vec3 cB = cleared ? glm::vec3(0.05f, 0.52f, 0.34f) : g.second;

                    if (drawSlantedCardButton(("##lvl_card_" + std::to_string(i)).c_str(),
                        cp, ImVec2(oCardW, oCardH), 7.0f,
                        label, "", "", cA, cB,
                        active, false, 0.82f, locked)) {
                        currentLevel = i;
                        syncLevelSelection();
                        sound.play(SfxType::UiClick);
                    }
                }
            }

            ImVec2 plrDockP0(wF - 24.0f - sideDockW, dockY);
            ImVec2 plrDockP1(wF - 24.0f, dockY + dockH);
            drawSlantedPanel(dl, plrDockP0, plrDockP1, -10.0f, pGrad.first, pGrad.second, 0.78f, 1.6f, false);

            std::string rightHdr = runLockedFighter
                ? "CHAMPION LOCKED IN  (CLICK NEW RUN TO SWITCH)"
                : "CHOOSE YOUR FIGHTER  [RIGHT]";
            ImVec2 pHdrSz = calcTextScaled(0.84f, rightHdr);
            drawTextScaled(dl, 0.84f, { plrDockP1.x - 20.0f - pHdrSz.x, plrDockP0.y + 8.0f },
                toCol32(pGrad.first, 1.0f), rightHdr);

            int plrCount = static_cast<int>(playableRoster.size());
            int plrCols = 2;
            int plrRows = (plrCount + plrCols - 1) / plrCols;
            float pGapX = 12.0f, pGapY = 10.0f;
            float pCardW = (sideDockW - 44.0f - pGapX * (plrCols - 1)) / plrCols;
            float pCardH = (dockH - 42.0f - pGapY * (plrRows - 1)) / std::max(1, plrRows);

            for (int i = 0; i < plrCount; ++i) {
                const auto& f = playableRoster[i];
                const auto& g = fighterGradients[i % fighterGradients.size()];
                SignatureInfo fSig = getFighterSignature(f.name);
                int row = i / plrCols;
                int col = i % plrCols;
                ImVec2 cp(plrDockP0.x + 22.0f + col * (pCardW + pGapX),
                    plrDockP0.y + 32.0f + row * (pCardH + pGapY));
                bool disabledFighter = (runLockedFighter && i != selectedPlayerIdx);
                if (drawSlantedCardButton(("##plr_card_" + std::to_string(i)).c_str(),
                    cp, ImVec2(pCardW, pCardH), -7.0f,
                    f.name, "[U] " + fSig.name, "", g.first, g.second,
                    i == selectedPlayerIdx, false, 0.98f, disabledFighter)) {
                    selectedPlayerIdx = i;
                    sound.play(SfxType::UiClick);
                }
            }

            float midW = std::max(170.0f, (plrDockP0.x - oppDockP1.x) - 36.0f);
            float fightPulse = 0.5f + 0.5f * std::sin(t * 5.0f);
            glm::vec3 fColA = glm::mix(glm::vec3(0.06f, 0.94f, 0.48f), glm::vec3(1.00f, 0.80f, 0.12f), fightPulse);
            glm::vec3 fColB = glm::mix(glm::vec3(0.02f, 0.72f, 0.98f), glm::vec3(0.98f, 0.34f, 0.14f), fightPulse);

            std::string launchTitle = isLevelMode
                ? ("LEVEL " + std::to_string(currentLevel + 1) + "!")
                : "FIGHT!";
            float launchH = runLockedFighter ? 72.0f : 86.0f;
            float launchY = runLockedFighter ? (dockY + 12.0f) : (dockY + 26.0f);

            if (drawSlantedCardButton("##FightLaunchBtn",
                ImVec2(centerX - midW * 0.5f, launchY), ImVec2(midW, launchH), 12.0f,
                launchTitle, "PRESS [ ENTER ]", "",
                fColA, fColB, true, true, 1.55f)) {
                sound.play(SfxType::UiClick);
                startArenaMatch();
            }

            if (runLockedFighter) {
                if (drawSlantedCardButton("##ResetLevelRunBtn",
                    ImVec2(centerX - midW * 0.44f, dockY + 94.0f), ImVec2(midW * 0.88f, 32.0f), 8.0f,
                    "NEW RUN", "", "",
                    { 0.96f, 0.42f, 0.16f }, { 0.66f, 0.14f, 0.18f }, false, true, 0.82f)) {
                    resetLevelRun();
                }
            }

            if (drawSlantedCardButton("##BackToModesBtn",
                ImVec2(centerX - midW * 0.44f, dockY + 134.0f), ImVec2(midW * 0.88f, 34.0f), 8.0f,
                "MODES  [ESC]", "", "",
                { 0.48f, 0.56f, 0.78f }, { 0.22f, 0.26f, 0.42f }, false, true, 0.84f)) {
                sound.play(SfxType::UiClick);
                currentScreen = GameScreen::ModeSelect;
            }

            ImGui::End();
            ImGui::PopStyleVar();
        }

        // =====================================================================
        // SCREEN 4: ARENA COMBAT BROADCAST HUD
        // =====================================================================
        else if (currentScreen == GameScreen::Arena) {
            bool isLevelMode = (gameMode == GameMode::LevelMode);

            ImGui::SetNextWindowPos(ImVec2(0, 0), ImGuiCond_Always);
            ImGui::SetNextWindowSize(ImVec2(wF, 146.0f), ImGuiCond_Always);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
            ImGui::Begin("##ArenaBroadcastHUD", nullptr,
                ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoBackground |
                ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings);

            ImDrawList* dl = ImGui::GetWindowDrawList();
            float wingW = wF * 0.375f;
            float barY = 12.0f;

            ImVec2 eP0(22.0f, barY), eP1(22.0f + wingW, barY + 106.0f);
            drawSlantedPanel(dl, eP0, eP1, 12.0f, eGrad.first, eGrad.second, 0.84f, 2.0f, enemyFuryTimer > 0.0f);
            drawTextScaled(dl, 1.12f, { eP0.x + 22.0f, eP0.y + 8.0f }, IM_COL32(255, 255, 255, 255),
                enemyFuryTimer > 0.0f ? (enemy.preset.name + " [FURY!]") : enemy.preset.name);
            drawRoundOrbs(dl, { eP1.x - 132.0f, eP0.y + 19.0f }, enemyRoundsWon, ROUNDS_TO_WIN, { 1.0f, 0.32f, 0.36f }, false);
            std::string eHpTxt = std::to_string(static_cast<int>(std::ceil(enemy.health))) + "/" + std::to_string(static_cast<int>(enemy.maxHealth));
            ImVec2 eHpSz = calcTextScaled(0.88f, eHpTxt);
            drawTextScaled(dl, 0.88f, { eP1.x - 22.0f - eHpSz.x, eP0.y + 11.0f }, IM_COL32(255, 160, 170, 255), eHpTxt);

            drawSegmentedBar(dl, { eP0.x + 22.0f, eP0.y + 38.0f }, wingW - 48.0f, 20.0f,
                enemy.health / enemy.maxHealth, { 0.98f, 0.16f, 0.28f }, { 1.00f, 0.52f, 0.16f }, 20, false, 4.0f);

            drawSegmentedBar(dl, { eP0.x + 22.0f, eP0.y + 65.0f }, (wingW - 56.0f) * 0.55f, 9.0f,
                enemyGuard / 100.0f, { 0.68f, 0.30f, 1.0f }, { 0.96f, 0.45f, 1.0f }, 10, false, 2.0f);
            auto w = combatAI.getWeights();
            drawTextScaled(dl, 0.72f, { eP0.x + 22.0f, eP0.y + 79.0f }, IM_COL32(210, 170, 255, 220),
                enemyGuardBrokenTimer > 0.0f ? "SHIELD BROKEN!" : ("GUARD   |   AI ADAPT: " + std::to_string(static_cast<int>(w.blockHeavyBias * 100)) + "%"));

            bool anyBuff = (playerFuryTimer > 0.0f || playerOverclockTimer > 0.0f || playerAegisTimer > 0.0f);
            ImVec2 pP0(wF - 22.0f - wingW, barY), pP1(wF - 22.0f, barY + 106.0f);
            drawSlantedPanel(dl, pP0, pP1, -12.0f, pGrad.first, pGrad.second, 0.84f, 2.0f, anyBuff);

            std::string buffTag;
            if (playerAegisTimer > 0.0f)          buffTag = "[AEGIS] ";
            else if (playerOverclockTimer > 0.0f) buffTag = "[OVERCLOCK] ";
            else if (playerFuryTimer > 0.0f)      buffTag = "[FURY] ";

            std::string pDispName = buffTag + player.preset.name;
            ImVec2 pNmSz = calcTextScaled(1.12f, pDispName);
            drawTextScaled(dl, 1.12f, { pP1.x - 22.0f - pNmSz.x, pP0.y + 8.0f },
                anyBuff ? IM_COL32(255, 224, 64, 255) : IM_COL32(255, 255, 255, 255), pDispName);
            drawRoundOrbs(dl, { pP0.x + 132.0f, pP0.y + 19.0f }, playerRoundsWon, ROUNDS_TO_WIN, { 0.14f, 0.96f, 0.56f }, true);
            std::string pHpTxt = std::to_string(static_cast<int>(std::ceil(player.health))) + "/" + std::to_string(static_cast<int>(player.maxHealth));
            drawTextScaled(dl, 0.88f, { pP0.x + 22.0f, pP0.y + 11.0f }, IM_COL32(120, 255, 180, 255), pHpTxt);

            drawSegmentedBar(dl, { pP0.x + 24.0f, pP0.y + 38.0f }, wingW - 48.0f, 20.0f,
                player.health / player.maxHealth, { 0.10f, 0.90f, 0.46f }, { 0.16f, 0.96f, 0.88f }, 20, true, -4.0f);

            float subW = (wingW - 68.0f) / 3.0f;
            drawSegmentedBar(dl, { pP0.x + 24.0f, pP0.y + 65.0f }, subW, 9.0f,
                player.stamina / 100.0f, { 1.0f, 0.72f, 0.12f }, { 1.0f, 0.92f, 0.35f }, 8, false, -2.0f);
            drawSegmentedBar(dl, { pP0.x + 34.0f + subW, pP0.y + 65.0f }, subW, 9.0f,
                player.energy / 100.0f,
                player.energy >= 50.0f ? activeSig.color : glm::vec3(0.32f, 0.44f, 0.68f),
                player.energy >= 50.0f ? glm::vec3(1.0f, 0.95f, 0.60f) : glm::vec3(0.45f, 0.56f, 0.80f),
                8, false, -2.0f);
            drawSegmentedBar(dl, { pP0.x + 44.0f + subW * 2.0f, pP0.y + 65.0f }, subW, 9.0f,
                playerGuard / 100.0f, { 0.68f, 0.30f, 1.0f }, { 0.96f, 0.45f, 1.0f }, 8, false, -2.0f);

            drawTextScaled(dl, 0.70f, { pP0.x + 24.0f, pP0.y + 79.0f }, IM_COL32(255, 215, 110, 230), "STAMINA");
            drawTextScaled(dl, 0.70f, { pP0.x + 34.0f + subW, pP0.y + 79.0f },
                player.energy >= 50.0f ? toCol32(activeSig.color, 1.0f) : IM_COL32(175, 195, 225, 200),
                player.energy >= 50.0f ? ("[U] " + activeSig.name) : "ENERGY");
            drawTextScaled(dl, 0.70f, { pP0.x + 44.0f + subW * 2.0f, pP0.y + 79.0f },
                playerGuardBrokenTimer > 0.0f ? IM_COL32(255, 90, 210, 255) : IM_COL32(210, 170, 255, 225),
                playerGuardBrokenTimer > 0.0f ? "BROKEN!" : "GUARD");

            std::string centerTop = isLevelMode
                ? ("LVL " + std::to_string(currentLevel + 1) + " • R" + std::to_string(roundNumber))
                : ("ROUND " + std::to_string(roundNumber) + " • " + shortArenaLabel(activeArena));
            ImVec2 aNmSz = calcTextScaled(0.82f, centerTop);
            drawTextScaled(dl, 0.82f, { wF * 0.5f - aNmSz.x * 0.5f, 10.0f },
                isLevelMode ? IM_COL32(255, 212, 66, 255) : toCol32(activeArena.primaryColor, 1.0f),
                centerTop);

            int secs = static_cast<int>(std::ceil(roundTimer));
            std::string clkTxt = (secs < 10 ? "0" : "") + std::to_string(secs);
            ImVec2 clkSz = calcTextScaled(1.80f, clkTxt);
            ImU32 clkCol = (secs <= 15) ? IM_COL32(255, 72, 82, 255) : IM_COL32(255, 255, 255, 255);
            drawSlantedPanel(dl, ImVec2(wF * 0.5f - 44, 29), ImVec2(wF * 0.5f + 44, 67), 8.0f,
                secs <= 15 ? glm::vec3(1.0f, 0.2f, 0.25f) : activeArena.primaryColor,
                activeArena.secondaryColor, 0.90f, 1.6f, secs <= 15);
            drawTextScaled(dl, 1.80f, { wF * 0.5f - clkSz.x * 0.5f, 30.0f }, clkCol, clkTxt);

            if (drawSlantedCardButton("##HudRematch", ImVec2(wF * 0.5f - 134.0f, 75.0f), ImVec2(86.0f, 26.0f), 6.0f,
                isLevelMode ? "RETRY" : "REMATCH", "", "",
                { 0.10f, 0.82f, 0.52f }, { 0.06f, 0.52f, 0.68f }, false, true, 0.74f)) {
                startArenaMatch();
            }
            if (drawSlantedCardButton("##HudSelect", ImVec2(wF * 0.5f - 40.0f, 75.0f), ImVec2(98.0f, 26.0f), 6.0f,
                isLevelMode ? "LADDER" : "ROSTER", "", "",
                { 0.22f, 0.64f, 0.98f }, { 0.14f, 0.34f, 0.78f }, false, true, 0.74f)) {
                currentScreen = GameScreen::CharacterSelect;
            }
            if (drawSlantedCardButton("##HudAudio", ImVec2(wF * 0.5f + 66.0f, 75.0f), ImVec2(72.0f, 26.0f), 6.0f,
                sfxEnabled ? "SFX ON" : "MUTED", "", "",
                sfxEnabled ? glm::vec3(0.95f, 0.68f, 0.14f) : glm::vec3(0.45f, 0.48f, 0.56f),
                { 0.45f, 0.25f, 0.12f }, false, true, 0.72f)) {
                sfxEnabled = !sfxEnabled;
            }

            if (player.comboCount >= 2) {
                std::string cTxt = std::to_string(player.comboCount) + " HIT COMBO!";
                ImVec2 cSz = calcTextScaled(1.22f, cTxt);
                drawTextScaled(dl, 1.22f, { wF * 0.5f - cSz.x * 0.5f, 108.0f }, IM_COL32(255, 222, 48, 255), cTxt);
            }
            else if (playerAegisTimer > 0.0f) {
                std::string bTxt = "AEGIS ARMOR (-40% DMG): " + std::to_string(static_cast<int>(std::ceil(playerAegisTimer))) + "s";
                ImVec2 bSz = calcTextScaled(0.95f, bTxt);
                drawTextScaled(dl, 0.95f, { wF * 0.5f - bSz.x * 0.5f, 110.0f }, IM_COL32(45, 255, 165, 255), bTxt);
            }
            else if (playerOverclockTimer > 0.0f) {
                std::string bTxt = "NEURAL OVERCLOCK (+30% SPD): " + std::to_string(static_cast<int>(std::ceil(playerOverclockTimer))) + "s";
                ImVec2 bSz = calcTextScaled(0.95f, bTxt);
                drawTextScaled(dl, 0.95f, { wF * 0.5f - bSz.x * 0.5f, 110.0f }, IM_COL32(45, 240, 255, 255), bTxt);
            }
            else if (playerFuryTimer > 0.0f) {
                std::string fTxt = "FURY SURGE (+35% DMG): " + std::to_string(static_cast<int>(std::ceil(playerFuryTimer))) + "s";
                ImVec2 fSz = calcTextScaled(0.95f, fTxt);
                drawTextScaled(dl, 0.95f, { wF * 0.5f - fSz.x * 0.5f, 110.0f }, IM_COL32(255, 195, 45, 255), fTxt);
            }
            else if (player.bannerTimer > 0.0f) {
                ImVec2 bSz = calcTextScaled(0.92f, player.activeMoveBanner);
                drawTextScaled(dl, 0.92f, { wF * 0.5f - bSz.x * 0.5f, 110.0f }, IM_COL32(85, 240, 255, 255), player.activeMoveBanner);
            }

            ImGui::End();
            ImGui::PopStyleVar();

            if (showMoveList) {
                ImGui::SetNextWindowPos(ImVec2(18, 134), ImGuiCond_Always);
                ImGui::SetNextWindowSize(ImVec2(368, 376), ImGuiCond_Always);
                ImGui::Begin("COMBAT MOVESET [TAB]", &showMoveList, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse);
                ImGui::BulletText("[WASD]         360° Run & Turn");
                ImGui::BulletText("[J x3]         Jab -> Cross -> Spinning Backfist");
                ImGui::BulletText("[K] / [WASD+K] Hook / Rising Uppercut Launch");
                ImGui::BulletText("[L] / [WASD+L] Low Kick (Slow) / Roundhouse");
                ImGui::BulletText("[I]            Spinning Elbow Counter");
                ImGui::BulletText("[O]            Leg Sweep Takedown");
                ImGui::BulletText("[U]            %s (50 EN)", activeSig.name.c_str());
                ImGui::BulletText("[B] / [SHIFT]  Shield / Phase Dodge");
                ImGui::BulletText("[T]            Crowd Taunt (+20 EN)");
                ImGui::Separator();
                ImGui::TextColored(ImVec4(activeSig.color.r, activeSig.color.g, activeSig.color.b, 1.0f),
                    "SIGNATURE [U]: %s", activeSig.name.c_str());
                ImGui::TextWrapped("%s", activeSig.shortDesc.c_str());
                ImGui::End();
            }

            if (matchEnded) {
                bool won = (playerRoundsWon >= ROUNDS_TO_WIN);
                ImGui::SetNextWindowPos(ImVec2(wF * 0.5f, hF * 0.45f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
                ImGui::SetNextWindowSize(ImVec2(450, isLevelMode ? 240.0f : 215.0f), ImGuiCond_Always);
                ImGui::Begin("##MatchResult", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove);

                if (isLevelMode && won && levelModeChampion) {
                    ImGui::SetWindowFontScale(1.85f);
                    ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.16f, 1.0f), "   ARENA CHAMPION!");
                    ImGui::SetWindowFontScale(1.0f);
                    ImGui::TextColored(ImVec4(0.25f, 1.0f, 0.65f, 1.0f),
                        "  %s conquered all %d levels! (%d-%d)",
                        player.preset.name.c_str(), totalLevels, playerRoundsWon, enemyRoundsWon);
                    ImGui::Separator();
                    ImGui::Spacing();
                    if (ImGui::Button("PLAY LEVEL MODE AGAIN  (ENTER)", ImVec2(-1, 42))) {
                        resetLevelRun();
                        startArenaMatch();
                    }
                    if (ImGui::Button("BACK TO MODE SELECT", ImVec2(-1, 36))) {
                        resetLevelRun();
                        currentScreen = GameScreen::ModeSelect;
                    }
                }
                else if (isLevelMode && won) {
                    int nextLvl = currentLevel + 1;
                    const auto& nextOpp = opponentRoster[nextLvl];
                    const auto& nextAr = arenaThemes[nextLvl % arenaThemes.size()];
                    ImGui::SetWindowFontScale(1.80f);
                    ImGui::TextColored(ImVec4(0.15f, 1.0f, 0.65f, 1.0f),
                        "   LEVEL %d CLEARED!", currentLevel + 1);
                    ImGui::SetWindowFontScale(1.0f);
                    ImGui::TextColored(ImVec4(1.0f, 0.86f, 0.30f, 1.0f),
                        "  UP NEXT: LEVEL %d — %s (%s)", nextLvl + 1, nextOpp.name.c_str(), shortArenaLabel(nextAr).c_str());
                    ImGui::Separator();
                    ImGui::Spacing();
                    if (ImGui::Button("NEXT LEVEL  (PRESS ENTER)", ImVec2(-1, 44))) {
                        currentLevel = nextLvl;
                        syncLevelSelection();
                        startArenaMatch();
                    }
                    if (ImGui::Button("VIEW LEVEL LADDER", ImVec2(-1, 34))) {
                        currentLevel = nextLvl;
                        syncLevelSelection();
                        currentScreen = GameScreen::CharacterSelect;
                    }
                    if (ImGui::Button("MODE SELECT", ImVec2(-1, 32))) {
                        currentLevel = nextLvl;
                        syncLevelSelection();
                        currentScreen = GameScreen::ModeSelect;
                    }
                }
                else if (isLevelMode && !won) {
                    ImGui::SetWindowFontScale(1.75f);
                    ImGui::TextColored(ImVec4(1.0f, 0.25f, 0.35f, 1.0f),
                        "  DEFEATED ON LEVEL %d", currentLevel + 1);
                    ImGui::SetWindowFontScale(1.0f);
                    ImGui::Text("  Final Rounds: %d - %d", playerRoundsWon, enemyRoundsWon);
                    ImGui::Separator();
                    ImGui::Spacing();
                    if (ImGui::Button("RETRY LEVEL  (PRESS ENTER)", ImVec2(-1, 42))) startArenaMatch();
                    if (ImGui::Button("LEVEL LADDER / NEW RUN", ImVec2(-1, 36))) currentScreen = GameScreen::CharacterSelect;
                    if (ImGui::Button("MODE SELECT", ImVec2(-1, 34))) currentScreen = GameScreen::ModeSelect;
                }
                else {
                    ImGui::SetWindowFontScale(2.0f);
                    ImGui::TextColored(won ? ImVec4(0.15f, 1.0f, 0.65f, 1.0f) : ImVec4(1.0f, 0.25f, 0.35f, 1.0f),
                        won ? "      VICTORY!" : "     DEFEATED");
                    ImGui::SetWindowFontScale(1.0f);
                    ImGui::Text("  Final Score: %d - %d", playerRoundsWon, enemyRoundsWon);
                    ImGui::Separator();
                    ImGui::Spacing();
                    if (ImGui::Button("REMATCH  (PRESS ENTER)", ImVec2(-1, 42))) startArenaMatch();
                    if (ImGui::Button("CHANGE FIGHTER / ARENA", ImVec2(-1, 36))) currentScreen = GameScreen::CharacterSelect;
                    if (ImGui::Button("MODE SELECT", ImVec2(-1, 34))) currentScreen = GameScreen::ModeSelect;
                }
                ImGui::End();
            }

            ImGui::SetNextWindowPos(ImVec2(wF - 458.0f, hF - 412.0f), ImGuiCond_Always);
            ImGui::SetNextWindowSize(ImVec2(440, 396), ImGuiCond_Always);
            ImGui::Begin("NEXUS QUICK-CHAT & TRASH TALK", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse);

            auto rel = nexus.getRelationship();
            ImGui::TextColored(ImVec4(0.2f, 0.9f, 1.0f, 1.0f),
                "Trust:%d  Respect:%d  Hostility:%d  Curiosity:%d",
                rel.trust, rel.respect, rel.hostility, rel.curiosity);
            ImGui::Checkbox("NEXUS Spoken Voice (TTS)", &voiceEnabled);
            ImGui::Separator();

            ImGui::BeginChild("ChatLog", ImVec2(0, 148), true);
            for (const auto& entry : chatHistory) {
                ImVec4 col = entry.isNexus ? ImVec4(0.25f, 0.92f, 1.0f, 1.0f) : ImVec4(1.0f, 0.88f, 0.38f, 1.0f);
                ImGui::TextColored(col, "%s:", entry.sender.c_str());
                auto lines = ArabicText::formatForImGui(entry.text, 44);
                for (const auto& line : lines) ImGui::TextUnformatted(line.c_str());
                ImGui::Spacing();
            }
            if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY()) ImGui::SetScrollHereY(1.0f);
            ImGui::EndChild();

            ImGui::Spacing();
            ImGui::TextColored(ImVec4(1.0f, 0.84f, 0.24f, 1.0f), "QUICK-CHAT BAR (CLICK TO TALK TO NEXUS):");
            ImVec2 baseCursor = ImGui::GetCursorScreenPos();
            float qBtnW = (ImGui::GetContentRegionAvail().x - 10.0f) * 0.5f;
            for (size_t i = 0; i < quickChats.size(); ++i) {
                const auto& qc = quickChats[i];
                int row = static_cast<int>(i / 2);
                int col = static_cast<int>(i % 2);
                ImVec2 qp(baseCursor.x + col * (qBtnW + 10.0f), baseCursor.y + row * 38.0f);
                if (drawSlantedCardButton(("##qc_" + std::to_string(i)).c_str(),
                    qp, ImVec2(qBtnW, 32.0f), 6.0f,
                    qc.label, "", "", qc.colA, qc.colB, false, true, 0.88f)) {
                    if ((now - lastQuickChatTime) > 1.0) {
                        lastQuickChatTime = now;
                        sound.play(SfxType::UiClick);
                        sound.play(i <= 3 ? SfxType::CrowdGasp : SfxType::CrowdCheer, 0.75f);
                        crowdExcitement = std::min(1.0f, crowdExcitement + 0.25f);
                        chatHistory.push_back({ "You", qc.message, false });
                        nexus.sendPlayerMessage(qc.message, combatAI.buildGameStateJson("player_quick_chat", activeArena.id));
                    }
                }
            }
            ImGui::End();
        }

        ImGui::Render();
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        glfwSwapBuffers(window);
    }

    sound.stop();
    voice.stop();
    nexus.stop();
    hdrPipe.destroy();
    shadowMap.destroy();
    playerModels.clear();
    enemyModels.clear();
    meshes.destroy();
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    glDeleteProgram(shadowProg);
    glDeleteProgram(skinnedShadowProg);
    glDeleteProgram(skyProg);
    glDeleteProgram(arenaProg);
    glDeleteProgram(skinnedProg);
    glDeleteProgram(holoProg);
    glDeleteProgram(postProg);
    glfwTerminate();
    return 0;
}