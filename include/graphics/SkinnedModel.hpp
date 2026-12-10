#pragma once
#include <glad/glad.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <assimp/Importer.hpp>
#include <assimp/postprocess.h>
#include <assimp/scene.h>
#include <stb_image.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

struct SkinnedVertex {
    glm::vec3 pos{ 0.0f };
    glm::vec3 normal{ 0.0f, 1.0f, 0.0f };
    glm::vec2 uv{ 0.0f };
    int       boneIDs[4] = { -1, -1, -1, -1 };
    float     weights[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
};

struct BoneInfo {
    int id = 0;
    glm::mat4 offset{ 1.0f };
};

struct NodeTRS {
    glm::vec3 pos{ 0.0f };
    glm::quat rot{ 1.0f, 0.0f, 0.0f, 0.0f };
    glm::vec3 scale{ 1.0f };

    static NodeTRS blend(const NodeTRS& a, const NodeTRS& b, float alpha) {
        NodeTRS r;
        r.pos = glm::mix(a.pos, b.pos, alpha);
        glm::quat bRot = (glm::dot(a.rot, b.rot) < 0.0f) ? -b.rot : b.rot;
        r.rot = glm::normalize(glm::slerp(a.rot, bRot, alpha));
        r.scale = glm::mix(a.scale, b.scale, alpha);
        return r;
    }

    glm::mat4 toMatrix() const {
        return glm::translate(glm::mat4(1.0f), pos)
            * glm::mat4_cast(rot)
            * glm::scale(glm::mat4(1.0f), scale);
    }
};

struct SkeletonNode {
    std::string name;
    glm::mat4 transformation{ 1.0f };
    NodeTRS bindTRS;
    bool isHips = false;
    bool isSpine = false;
    std::vector<SkeletonNode> children;
};

struct KeyVec3 { float time; glm::vec3 val; };
struct KeyQuat { float time; glm::quat val; };

struct BoneChannel {
    std::vector<KeyVec3> positions;
    std::vector<KeyQuat> rotations;
    std::vector<KeyVec3> scales;

    NodeTRS sampleTRS(float t, const NodeTRS& bindPose) const {
        NodeTRS trs;
        trs.pos = interpVec3(positions, t, bindPose.pos);
        trs.rot = interpQuat(rotations, t, bindPose.rot);
        trs.scale = interpVec3(scales, t, bindPose.scale);
        return trs;
    }

private:
    static glm::vec3 interpVec3(const std::vector<KeyVec3>& keys, float t, const glm::vec3& def) {
        if (keys.empty()) return def;
        if (keys.size() == 1) return keys[0].val;
        for (size_t i = 0; i + 1 < keys.size(); ++i) {
            if (t <= keys[i + 1].time) {
                float dt = keys[i + 1].time - keys[i].time;
                float f = (dt > 0.0001f) ? std::clamp((t - keys[i].time) / dt, 0.0f, 1.0f) : 0.0f;
                return glm::mix(keys[i].val, keys[i + 1].val, f);
            }
        }
        return keys.back().val;
    }

    static glm::quat interpQuat(const std::vector<KeyQuat>& keys, float t, const glm::quat& def) {
        if (keys.empty()) return def;
        if (keys.size() == 1) return keys[0].val;
        for (size_t i = 0; i + 1 < keys.size(); ++i) {
            if (t <= keys[i + 1].time) {
                float dt = keys[i + 1].time - keys[i].time;
                float f = (dt > 0.0001f) ? std::clamp((t - keys[i].time) / dt, 0.0f, 1.0f) : 0.0f;
                glm::quat q1 = keys[i].val;
                glm::quat q2 = (glm::dot(q1, keys[i + 1].val) < 0.0f) ? -keys[i + 1].val : keys[i + 1].val;
                return glm::normalize(glm::slerp(q1, q2, f));
            }
        }
        return keys.back().val;
    }
};

struct AnimationClip {
    std::string key;
    float duration = 1.0f;
    float ticksPerSec = 25.0f;
    bool  loop = true;
    glm::vec2 rootStartXZ{ 0.0f };
    std::unordered_map<std::string, BoneChannel> channels;
};

struct SkinnedSubMesh {
    GLuint vao = 0;
    GLuint vbo = 0;
    GLuint ebo = 0;
    GLsizei indexCount = 0;
    GLuint diffuseTex = 0;
    glm::vec3 diffuseColor{ 1.0f };
    std::vector<SkinnedVertex> cpuVerts;
};

class SkinnedCharacter {
public:
    static constexpr int MAX_BONES = 100;

    SkinnedCharacter() {
        finalBones_.assign(MAX_BONES, glm::mat4(1.0f));
    }

    ~SkinnedCharacter() { destroy(); }
    SkinnedCharacter(const SkinnedCharacter&) = delete;
    SkinnedCharacter& operator=(const SkinnedCharacter&) = delete;

    bool isLoaded() const { return loaded_; }

    void destroy() {
        for (auto& m : meshes_) {
            if (m.vao) glDeleteVertexArrays(1, &m.vao);
            if (m.vbo) glDeleteBuffers(1, &m.vbo);
            if (m.ebo) glDeleteBuffers(1, &m.ebo);
        }
        for (auto& kv : textureCache_) {
            if (kv.second) glDeleteTextures(1, &kv.second);
        }
        meshes_.clear();
        textureCache_.clear();
        boneMap_.clear();
        clips_.clear();
        loaded_ = false;
    }

    bool loadAuto(const std::string& key, const std::string& fallbackKey) {
        namespace fs = std::filesystem;
        std::string folder = "assets/models/" + key;

        if (fs::exists(folder) && fs::is_directory(folder)) {
            std::vector<std::string> baseCandidates = {
                folder + "/model.glb", folder + "/model.fbx",
                folder + "/idle.glb",  folder + "/idle.fbx"
            };
            for (const auto& base : baseCandidates) {
                if (fs::exists(base) && loadBaseModel(base)) {
                    // Core clips
                    loadExtraClip(folder + "/idle", "idle", true);
                    loadExtraClip(folder + "/walk", "walk", true);
                    loadExtraClip(folder + "/punch", "punch", false);
                    loadExtraClip(folder + "/heavy", "heavy", false);
                    loadExtraClip(folder + "/kick", "kick", false);
                    loadExtraClip(folder + "/block", "block", true);
                    loadExtraClip(folder + "/hit", "hit", false);
                    loadExtraClip(folder + "/death", "death", false);
                    // Extended move clips (optional — automatically falls back with procedural motion if absent)
                    loadExtraClip(folder + "/finisher", "finisher", false);
                    loadExtraClip(folder + "/uppercut", "uppercut", false);
                    loadExtraClip(folder + "/roundhouse", "roundhouse", false);
                    loadExtraClip(folder + "/elbow", "elbow", false);
                    loadExtraClip(folder + "/sweep", "sweep", false);
                    loadExtraClip(folder + "/dodge", "dodge", false);
                    return true;
                }
            }
        }

        std::vector<std::string> singleCandidates = {
            "assets/models/" + key + ".glb",
            "assets/models/" + key + ".fbx",
            "assets/models/" + fallbackKey + ".glb",
            "assets/models/" + fallbackKey + ".fbx"
        };
        for (const auto& path : singleCandidates) {
            if (fs::exists(path) && loadBaseModel(path)) {
                return true;
            }
        }
        return false;
    }

    void playClip(const std::string& clipName, float fadeSeconds = -1.0f) {
        requestedMove_ = clipName;
        std::string target = resolveClipAlias(clipName);

        if (fadeSeconds < 0.0f) {
            bool fastAction = (target != "idle" && target != "walk");
            fadeSeconds = fastAction ? 0.075f : 0.14f;
        }

        if (target != activeClip_) {
            if (!activeClip_.empty() && fadeSeconds > 0.001f) {
                prevClip_ = activeClip_;
                prevAnimTime_ = animTime_;
                blendDuration_ = fadeSeconds;
                blendTimer_ = 0.0f;
            }
            else {
                prevClip_.clear();
                blendTimer_ = blendDuration_;
            }
            activeClip_ = target;
            animTime_ = 0.0f;
        }
    }

    void update(float dt) {
        if (!loaded_ || activeClip_.empty() || !clips_.count(activeClip_)) return;
        if (dt <= 0.0f) return;

        float speedMult = 1.0f;
        if (requestedMove_ == "punch")      speedMult = 1.25f;
        else if (requestedMove_ == "finisher")   speedMult = 1.35f;
        else if (requestedMove_ == "elbow")      speedMult = 1.32f;
        else if (requestedMove_ == "roundhouse") speedMult = 1.20f;
        else if (requestedMove_ == "sweep")      speedMult = 1.22f;

        const auto& curClip = clips_[activeClip_];
        animTime_ = advanceClipTime(curClip, animTime_, dt * speedMult);

        const AnimationClip* prevPtr = nullptr;
        float blendAlpha = 1.0f;
        if (!prevClip_.empty() && clips_.count(prevClip_) && blendTimer_ < blendDuration_) {
            blendTimer_ += dt;
            const auto& pClip = clips_[prevClip_];
            prevAnimTime_ = advanceClipTime(pClip, prevAnimTime_, dt);

            float raw = std::clamp(blendTimer_ / std::max(0.001f, blendDuration_), 0.0f, 1.0f);
            blendAlpha = raw * raw * (3.0f - 2.0f * raw);
            if (blendAlpha < 0.999f) {
                prevPtr = &pClip;
            }
            else {
                prevClip_.clear();
            }
        }

        evaluateHierarchy(rootNode_, glm::mat4(1.0f), &curClip, animTime_, prevPtr, prevAnimTime_, blendAlpha);
    }

    void draw(GLuint skinnedProg, const glm::vec3& pos, float yaw, float bulkScale,
        float hitFlash, const glm::vec3& rimColor) const {
        if (!loaded_) return;

        // Add distinct kinetic pose offsets for extended moves (uppercut hop, sweep crouch, finisher spin)
        float extraY = 0.0f;
        float extraYaw = 0.0f;
        float pitch = 0.0f;
        float progress = 0.0f;
        if (!activeClip_.empty() && clips_.count(activeClip_)) {
            const auto& c = clips_.at(activeClip_);
            if (c.duration > 0.001f) progress = std::clamp(animTime_ / c.duration, 0.0f, 1.0f);
        }
        float arc = std::sin(progress * 3.14159265f);

        if (requestedMove_ == "uppercut" && !clips_.count("uppercut")) {
            extraY = arc * 0.34f;
            pitch = -arc * 0.16f;
        }
        else if (requestedMove_ == "sweep" && !clips_.count("sweep")) {
            extraY = -arc * 0.28f;
            extraYaw = arc * 0.85f;
        }
        else if (requestedMove_ == "finisher" && !clips_.count("finisher")) {
            extraYaw = progress * 6.2831853f; // Full 360 spinning backfist
        }
        else if (requestedMove_ == "roundhouse" && !clips_.count("roundhouse")) {
            extraY = arc * 0.14f;
            extraYaw = arc * 0.55f;
        }
        else if (requestedMove_ == "dodge" && !clips_.count("dodge")) {
            pitch = arc * 0.32f;
        }

        glm::mat4 model = glm::translate(glm::mat4(1.0f), pos + glm::vec3(0.0f, normYOffset_ * bulkScale + extraY, 0.0f));
        model = glm::rotate(model, yaw + extraYaw, { 0.0f, 1.0f, 0.0f });
        if (std::abs(pitch) > 0.001f) {
            model = glm::rotate(model, pitch, { 1.0f, 0.0f, 0.0f });
        }
        model = glm::scale(model, glm::vec3(normScale_ * bulkScale));

        GLint locModel = glGetUniformLocation(skinnedProg, "uModel");
        GLint locBones = glGetUniformLocation(skinnedProg, "uBones");
        GLint locRim = glGetUniformLocation(skinnedProg, "uRimColor");
        GLint locHitFlash = glGetUniformLocation(skinnedProg, "uHitFlash");
        GLint locBaseColor = glGetUniformLocation(skinnedProg, "uBaseColor");
        GLint locHasTexture = glGetUniformLocation(skinnedProg, "uHasTexture");
        GLint locDiffuseMap = glGetUniformLocation(skinnedProg, "uDiffuseMap");

        if (locModel >= 0)    glUniformMatrix4fv(locModel, 1, GL_FALSE, glm::value_ptr(model));
        if (locBones >= 0)    glUniformMatrix4fv(locBones, MAX_BONES, GL_FALSE, glm::value_ptr(finalBones_[0]));
        if (locRim >= 0)      glUniform3fv(locRim, 1, glm::value_ptr(rimColor));
        if (locHitFlash >= 0) glUniform1f(locHitFlash, hitFlash);

        for (const auto& sm : meshes_) {
            if (locBaseColor >= 0)  glUniform3fv(locBaseColor, 1, glm::value_ptr(sm.diffuseColor));
            if (locHasTexture >= 0) glUniform1i(locHasTexture, sm.diffuseTex != 0 ? 1 : 0);
            if (locDiffuseMap >= 0 && sm.diffuseTex != 0) {
                glActiveTexture(GL_TEXTURE0);
                glBindTexture(GL_TEXTURE_2D, sm.diffuseTex);
                glUniform1i(locDiffuseMap, 0);
            }
            glBindVertexArray(sm.vao);
            glDrawElements(GL_TRIANGLES, sm.indexCount, GL_UNSIGNED_INT, 0);
        }
        glBindVertexArray(0);
    }

private:
    std::string resolveClipAlias(const std::string& name) const {
        if (clips_.count(name)) return name;
        if (name == "finisher" || name == "elbow") {
            if (clips_.count("heavy")) return "heavy";
            if (clips_.count("punch")) return "punch";
        }
        if (name == "uppercut") {
            if (clips_.count("heavy")) return "heavy";
            if (clips_.count("punch")) return "punch";
        }
        if (name == "roundhouse" || name == "sweep") {
            if (clips_.count("kick"))  return "kick";
            if (clips_.count("heavy")) return "heavy";
        }
        if (name == "dodge") {
            if (clips_.count("block")) return "block";
            if (clips_.count("walk"))  return "walk";
        }
        if ((name == "heavy" || name == "kick") && clips_.count("punch")) return "punch";
        if (clips_.count("idle")) return "idle";
        return defaultClip_;
    }

    static float advanceClipTime(const AnimationClip& clip, float curTime, float dt) {
        float tps = (clip.ticksPerSec > 0.001f) ? clip.ticksPerSec : 25.0f;
        curTime += dt * tps;
        if (clip.duration > 0.001f) {
            if (clip.loop) curTime = std::fmod(curTime, clip.duration);
            else           curTime = std::min(curTime, clip.duration - 0.001f);
        }
        return curTime;
    }

    static glm::mat4 aiToGlm(const aiMatrix4x4& m) {
        glm::mat4 r;
        r[0][0] = m.a1; r[1][0] = m.a2; r[2][0] = m.a3; r[3][0] = m.a4;
        r[0][1] = m.b1; r[1][1] = m.b2; r[2][1] = m.b3; r[3][1] = m.b4;
        r[0][2] = m.c1; r[1][2] = m.c2; r[2][2] = m.c3; r[3][2] = m.c4;
        r[0][3] = m.d1; r[1][3] = m.d2; r[2][3] = m.d3; r[3][3] = m.d4;
        return r;
    }

    static std::string toLower(std::string s) {
        std::transform(s.begin(), s.end(), s.begin(),
            [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return s;
    }

    static std::string classifyClipName(const std::string& rawName, unsigned int index, unsigned int totalCount) {
        if (totalCount == 1) return "idle";
        std::string lower = toLower(rawName);
        if (lower.find("death") != std::string::npos || lower.find("die") != std::string::npos ||
            lower.find("dying") != std::string::npos || lower.find("knock") != std::string::npos) return "death";
        if (lower.find("hit") != std::string::npos || lower.find("react") != std::string::npos ||
            lower.find("hurt") != std::string::npos) return "hit";
        if (lower.find("uppercut") != std::string::npos) return "uppercut";
        if (lower.find("roundhouse") != std::string::npos) return "roundhouse";
        if (lower.find("elbow") != std::string::npos || lower.find("knee") != std::string::npos) return "elbow";
        if (lower.find("sweep") != std::string::npos || lower.find("trip") != std::string::npos) return "sweep";
        if (lower.find("spin") != std::string::npos || lower.find("finish") != std::string::npos) return "finisher";
        if (lower.find("heavy") != std::string::npos || lower.find("hook") != std::string::npos ||
            lower.find("slash") != std::string::npos) return "heavy";
        if (lower.find("kick") != std::string::npos) return "kick";
        if (lower.find("punch") != std::string::npos || lower.find("jab") != std::string::npos ||
            lower.find("attack") != std::string::npos || lower.find("melee") != std::string::npos) return "punch";
        if (lower.find("dodge") != std::string::npos || lower.find("evade") != std::string::npos ||
            lower.find("roll") != std::string::npos) return "dodge";
        if (lower.find("block") != std::string::npos || lower.find("guard") != std::string::npos ||
            lower.find("duck") != std::string::npos || lower.find("crouch") != std::string::npos) return "block";
        if (lower.find("walk") != std::string::npos || lower.find("run") != std::string::npos ||
            lower.find("jog") != std::string::npos) return "walk";
        if (lower.find("idle") != std::string::npos) return "idle";
        return (index == 0) ? "idle" : rawName;
    }

    bool loadBaseModel(const std::string& path) {
        Assimp::Importer importer;
        const aiScene* scene = importer.ReadFile(
            path,
            aiProcess_Triangulate | aiProcess_GenSmoothNormals |
            aiProcess_FlipUVs | aiProcess_LimitBoneWeights);

        if (!scene || !scene->mRootNode || (scene->mFlags & AI_SCENE_FLAGS_INCOMPLETE)) {
            std::cerr << "[Assimp] Failed to load " << path << ": " << importer.GetErrorString() << "\n";
            return false;
        }

        baseDir_ = std::filesystem::path(path).parent_path().string();
        copyNodeTree(scene->mRootNode, rootNode_);
        processNode(scene->mRootNode, scene);

        for (unsigned int i = 0; i < scene->mNumAnimations; ++i) {
            std::string rawName = scene->mAnimations[i]->mName.C_Str();
            std::string clipKey = classifyClipName(rawName, i, scene->mNumAnimations);
            bool loop = (clipKey == "idle" || clipKey == "walk" || clipKey == "block");
            if (!clips_.count(clipKey)) {
                clips_[clipKey] = extractClip(scene->mAnimations[i], clipKey, loop);
            }
            if (defaultClip_.empty()) defaultClip_ = clipKey;
        }

        const AnimationClip* initClip = (!defaultClip_.empty() && clips_.count(defaultClip_))
            ? &clips_[defaultClip_] : nullptr;
        evaluateHierarchy(rootNode_, glm::mat4(1.0f), initClip, 0.0f, nullptr, 0.0f, 1.0f);
        normalizeHeight();

        for (auto& m : meshes_) m.cpuVerts.clear();

        activeClip_ = clips_.count("idle") ? "idle" : defaultClip_;
        requestedMove_ = activeClip_;
        loaded_ = !meshes_.empty();
        return loaded_;
    }

    void loadExtraClip(const std::string& pathNoExt, const std::string& clipName, bool loop) {
        namespace fs = std::filesystem;
        std::string fullPath;
        if (fs::exists(pathNoExt + ".glb"))      fullPath = pathNoExt + ".glb";
        else if (fs::exists(pathNoExt + ".fbx")) fullPath = pathNoExt + ".fbx";
        else return;

        Assimp::Importer importer;
        const aiScene* scene = importer.ReadFile(fullPath, aiProcess_Triangulate);
        if (!scene || scene->mNumAnimations == 0) return;

        clips_[clipName] = extractClip(scene->mAnimations[0], clipName, loop);
        if (defaultClip_.empty()) defaultClip_ = clipName;
    }

    AnimationClip extractClip(const aiAnimation* anim, const std::string& key, bool loop) {
        AnimationClip clip;
        clip.key = key;
        clip.duration = static_cast<float>(anim->mDuration);
        clip.ticksPerSec = (anim->mTicksPerSecond > 0.0) ? static_cast<float>(anim->mTicksPerSecond) : 25.0f;
        clip.loop = loop;

        for (unsigned int i = 0; i < anim->mNumChannels; ++i) {
            const aiNodeAnim* ch = anim->mChannels[i];
            BoneChannel bc;
            for (unsigned int k = 0; k < ch->mNumPositionKeys; ++k) {
                auto v = ch->mPositionKeys[k].mValue;
                bc.positions.push_back({ static_cast<float>(ch->mPositionKeys[k].mTime), {v.x, v.y, v.z} });
            }
            for (unsigned int k = 0; k < ch->mNumRotationKeys; ++k) {
                auto q = ch->mRotationKeys[k].mValue;
                bc.rotations.push_back({ static_cast<float>(ch->mRotationKeys[k].mTime),
                                        glm::normalize(glm::quat(q.w, q.x, q.y, q.z)) });
            }
            for (unsigned int k = 0; k < ch->mNumScalingKeys; ++k) {
                auto s = ch->mScalingKeys[k].mValue;
                bc.scales.push_back({ static_cast<float>(ch->mScalingKeys[k].mTime), {s.x, s.y, s.z} });
            }

            std::string nodeName = ch->mNodeName.C_Str();
            std::string lower = toLower(nodeName);
            if ((lower.find("hips") != std::string::npos || lower.find("pelvis") != std::string::npos) &&
                !bc.positions.empty()) {
                clip.rootStartXZ = { bc.positions[0].val.x, bc.positions[0].val.z };
            }
            clip.channels[nodeName] = std::move(bc);
        }
        return clip;
    }

    void copyNodeTree(const aiNode* src, SkeletonNode& dst) {
        dst.name = src->mName.C_Str();
        dst.transformation = aiToGlm(src->mTransformation);

        std::string lower = toLower(dst.name);
        dst.isHips = (lower.find("hips") != std::string::npos || lower.find("pelvis") != std::string::npos);
        dst.isSpine = (lower.find("spine") != std::string::npos || lower.find("chest") != std::string::npos);

        aiVector3D s, p;
        aiQuaternion r;
        src->mTransformation.Decompose(s, r, p);
        dst.bindTRS.pos = { p.x, p.y, p.z };
        dst.bindTRS.rot = glm::normalize(glm::quat(r.w, r.x, r.y, r.z));
        dst.bindTRS.scale = { s.x, s.y, s.z };

        dst.children.resize(src->mNumChildren);
        for (unsigned int i = 0; i < src->mNumChildren; ++i) {
            copyNodeTree(src->mChildren[i], dst.children[i]);
        }
    }

    void processNode(const aiNode* node, const aiScene* scene) {
        for (unsigned int i = 0; i < node->mNumMeshes; ++i) {
            meshes_.push_back(processMesh(scene->mMeshes[node->mMeshes[i]], scene));
        }
        for (unsigned int i = 0; i < node->mNumChildren; ++i) {
            processNode(node->mChildren[i], scene);
        }
    }

    SkinnedSubMesh processMesh(const aiMesh* mesh, const aiScene* scene) {
        std::vector<SkinnedVertex> verts(mesh->mNumVertices);
        std::vector<unsigned int> indices;

        for (unsigned int i = 0; i < mesh->mNumVertices; ++i) {
            verts[i].pos = { mesh->mVertices[i].x, mesh->mVertices[i].y, mesh->mVertices[i].z };
            if (mesh->HasNormals()) {
                verts[i].normal = { mesh->mNormals[i].x, mesh->mNormals[i].y, mesh->mNormals[i].z };
            }
            if (mesh->mTextureCoords[0]) {
                verts[i].uv = { mesh->mTextureCoords[0][i].x, mesh->mTextureCoords[0][i].y };
            }
        }

        for (unsigned int i = 0; i < mesh->mNumFaces; ++i) {
            const aiFace& face = mesh->mFaces[i];
            for (unsigned int j = 0; j < face.mNumIndices; ++j) {
                indices.push_back(face.mIndices[j]);
            }
        }

        for (unsigned int b = 0; b < mesh->mNumBones; ++b) {
            const aiBone* bone = mesh->mBones[b];
            std::string bName = bone->mName.C_Str();
            int boneID = 0;
            auto it = boneMap_.find(bName);
            if (it == boneMap_.end()) {
                boneID = static_cast<int>(boneMap_.size());
                if (boneID >= MAX_BONES) continue;
                boneMap_[bName] = { boneID, aiToGlm(bone->mOffsetMatrix) };
            }
            else {
                boneID = it->second.id;
            }
            for (unsigned int w = 0; w < bone->mNumWeights; ++w) {
                unsigned int vIdx = bone->mWeights[w].mVertexId;
                float weight = bone->mWeights[w].mWeight;
                if (vIdx >= verts.size() || weight <= 0.0f) continue;
                for (int slot = 0; slot < 4; ++slot) {
                    if (verts[vIdx].boneIDs[slot] < 0) {
                        verts[vIdx].boneIDs[slot] = boneID;
                        verts[vIdx].weights[slot] = weight;
                        break;
                    }
                }
            }
        }

        for (auto& v : verts) {
            float sum = v.weights[0] + v.weights[1] + v.weights[2] + v.weights[3];
            if (sum > 0.0001f) {
                for (int slot = 0; slot < 4; ++slot) v.weights[slot] /= sum;
            }
        }

        SkinnedSubMesh sm;
        sm.indexCount = static_cast<GLsizei>(indices.size());
        sm.cpuVerts = verts;

        if (mesh->mMaterialIndex < scene->mNumMaterials) {
            const aiMaterial* mat = scene->mMaterials[mesh->mMaterialIndex];
            aiColor4D col(1.0f, 1.0f, 1.0f, 1.0f);
            if (aiGetMaterialColor(mat, AI_MATKEY_COLOR_DIFFUSE, &col) == AI_SUCCESS) {
                sm.diffuseColor = { col.r, col.g, col.b };
            }
            aiString texPath;
            if (mat->GetTexture(aiTextureType_BASE_COLOR, 0, &texPath) == AI_SUCCESS ||
                mat->GetTexture(aiTextureType_DIFFUSE, 0, &texPath) == AI_SUCCESS) {
                sm.diffuseTex = loadTexture(texPath.C_Str(), scene);
            }
        }

        glGenVertexArrays(1, &sm.vao);
        glGenBuffers(1, &sm.vbo);
        glGenBuffers(1, &sm.ebo);
        glBindVertexArray(sm.vao);

        glBindBuffer(GL_ARRAY_BUFFER, sm.vbo);
        glBufferData(GL_ARRAY_BUFFER, verts.size() * sizeof(SkinnedVertex), verts.data(), GL_STATIC_DRAW);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, sm.ebo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, indices.size() * sizeof(unsigned int), indices.data(), GL_STATIC_DRAW);

        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(SkinnedVertex), (void*)offsetof(SkinnedVertex, pos));
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(SkinnedVertex), (void*)offsetof(SkinnedVertex, normal));
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(SkinnedVertex), (void*)offsetof(SkinnedVertex, uv));
        glEnableVertexAttribArray(2);
        glVertexAttribIPointer(3, 4, GL_INT, sizeof(SkinnedVertex), (void*)offsetof(SkinnedVertex, boneIDs));
        glEnableVertexAttribArray(3);
        glVertexAttribPointer(4, 4, GL_FLOAT, GL_FALSE, sizeof(SkinnedVertex), (void*)offsetof(SkinnedVertex, weights));
        glEnableVertexAttribArray(4);

        glBindVertexArray(0);
        return sm;
    }

    GLuint loadTexture(const std::string& texPath, const aiScene* scene) {
        if (textureCache_.count(texPath)) return textureCache_[texPath];

        int w = 0, h = 0, comp = 0;
        unsigned char* pixels = nullptr;
        bool freeWithStbi = false;

        const aiTexture* embedded = scene->GetEmbeddedTexture(texPath.c_str());
        if (embedded) {
            if (embedded->mHeight == 0) {
                pixels = stbi_load_from_memory(reinterpret_cast<const unsigned char*>(embedded->pcData),
                    static_cast<int>(embedded->mWidth), &w, &h, &comp, 4);
                freeWithStbi = true;
            }
            else {
                w = static_cast<int>(embedded->mWidth);
                h = static_cast<int>(embedded->mHeight);
                pixels = reinterpret_cast<unsigned char*>(embedded->pcData);
            }
        }
        else {
            namespace fs = std::filesystem;
            std::string fileOnly = fs::path(texPath).filename().string();
            std::vector<fs::path> searchPaths = {
                fs::path(baseDir_) / fileOnly,
                fs::path(baseDir_) / texPath,
                fs::path(baseDir_) / "Textures" / fileOnly,
                fs::path(baseDir_) / "textures" / fileOnly,
                fs::path(baseDir_).parent_path() / "Textures" / fileOnly
            };
            for (const auto& candidate : searchPaths) {
                if (fs::exists(candidate)) {
                    pixels = stbi_load(candidate.string().c_str(), &w, &h, &comp, 4);
                    freeWithStbi = true;
                    break;
                }
            }
        }

        if (!pixels) return 0;

        GLuint tex = 0;
        glGenTextures(1, &tex);
        glBindTexture(GL_TEXTURE_2D, tex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
        glGenerateMipmap(GL_TEXTURE_2D);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

        if (freeWithStbi) stbi_image_free(pixels);
        textureCache_[texPath] = tex;
        return tex;
    }

    void evaluateHierarchy(const SkeletonNode& node, const glm::mat4& parentTransform,
        const AnimationClip* curClip, float curTime,
        const AnimationClip* prevClip, float prevTime, float blendAlpha) {
        glm::mat4 nodeTransform = node.transformation;

        bool hasCur = (curClip && curClip->channels.count(node.name));
        bool hasPrev = (prevClip && prevClip->channels.count(node.name));

        if (hasCur || hasPrev) {
            NodeTRS curTRS = hasCur ? curClip->channels.at(node.name).sampleTRS(curTime, node.bindTRS) : node.bindTRS;
            NodeTRS prevTRS = hasPrev ? prevClip->channels.at(node.name).sampleTRS(prevTime, node.bindTRS) : node.bindTRS;

            if (node.isHips) {
                if (curClip && curClip->key != "death") {
                    curTRS.pos.x = node.bindTRS.pos.x + (curTRS.pos.x - curClip->rootStartXZ.x) * 0.15f;
                    curTRS.pos.z = node.bindTRS.pos.z + (curTRS.pos.z - curClip->rootStartXZ.y) * 0.15f;
                }
                if (prevClip && prevClip->key != "death") {
                    prevTRS.pos.x = node.bindTRS.pos.x + (prevTRS.pos.x - prevClip->rootStartXZ.x) * 0.15f;
                    prevTRS.pos.z = node.bindTRS.pos.z + (prevTRS.pos.z - prevClip->rootStartXZ.y) * 0.15f;
                }
            }

            NodeTRS finalTRS = prevClip ? NodeTRS::blend(prevTRS, curTRS, blendAlpha) : curTRS;

            // Extra upper-body torque for Elbow & Finisher moves
            if (node.isSpine && (requestedMove_ == "elbow" || requestedMove_ == "finisher")) {
                float p = (curClip && curClip->duration > 0.001f) ? std::clamp(curTime / curClip->duration, 0.0f, 1.0f) : 0.0f;
                float twist = std::sin(p * 3.14159f) * 0.45f;
                finalTRS.rot = glm::normalize(finalTRS.rot * glm::angleAxis(twist, glm::vec3(0.0f, 1.0f, 0.0f)));
            }

            nodeTransform = finalTRS.toMatrix();
        }

        glm::mat4 globalTransform = parentTransform * nodeTransform;
        auto boneIt = boneMap_.find(node.name);
        if (boneIt != boneMap_.end()) {
            finalBones_[boneIt->second.id] = globalTransform * boneIt->second.offset;
        }
        for (const auto& child : node.children) {
            evaluateHierarchy(child, globalTransform, curClip, curTime, prevClip, prevTime, blendAlpha);
        }
    }

    void normalizeHeight() {
        float minY = 1e9f, maxY = -1e9f;
        for (const auto& sm : meshes_) {
            for (const auto& v : sm.cpuVerts) {
                glm::mat4 skin(0.0f);
                float totalW = 0.0f;
                for (int i = 0; i < 4; ++i) {
                    if (v.boneIDs[i] >= 0 && v.boneIDs[i] < MAX_BONES && v.weights[i] > 0.0f) {
                        skin += finalBones_[v.boneIDs[i]] * v.weights[i];
                        totalW += v.weights[i];
                    }
                }
                if (totalW < 0.001f) skin = glm::mat4(1.0f);
                glm::vec4 p = skin * glm::vec4(v.pos, 1.0f);
                minY = std::min(minY, p.y);
                maxY = std::max(maxY, p.y);
            }
        }
        float height = maxY - minY;
        if (height > 0.001f) {
            normScale_ = 1.85f / height;
            normYOffset_ = -minY * normScale_;
        }
    }

    bool loaded_ = false;
    std::string baseDir_;
    SkeletonNode rootNode_;
    std::vector<SkinnedSubMesh> meshes_;
    std::unordered_map<std::string, BoneInfo> boneMap_;
    std::unordered_map<std::string, AnimationClip> clips_;
    std::unordered_map<std::string, GLuint> textureCache_;
    std::vector<glm::mat4> finalBones_;

    std::string defaultClip_;
    std::string activeClip_;
    std::string requestedMove_;
    std::string prevClip_;
    float animTime_ = 0.0f;
    float prevAnimTime_ = 0.0f;
    float blendTimer_ = 1.0f;
    float blendDuration_ = 0.14f;
    float normScale_ = 1.0f;
    float normYOffset_ = 0.0f;
};