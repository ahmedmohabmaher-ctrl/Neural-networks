#pragma once
#include <glad/glad.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <vector>

struct Mesh {
    GLuint vao = 0;
    GLuint vbo = 0;
    GLuint ebo = 0;
    GLsizei indexCount = 0;

    void draw() const {
        glBindVertexArray(vao);
        glDrawElements(GL_TRIANGLES, indexCount, GL_UNSIGNED_INT, 0);
    }

    void destroy() {
        if (vao) glDeleteVertexArrays(1, &vao);
        if (vbo) glDeleteBuffers(1, &vbo);
        if (ebo) glDeleteBuffers(1, &ebo);
        vao = vbo = ebo = 0;
        indexCount = 0;
    }
};

namespace MeshBuilder {

    constexpr float PI = 3.14159265359f;

    inline Mesh uploadMesh(const std::vector<float>& verts, const std::vector<unsigned int>& indices) {
        Mesh m;
        m.indexCount = static_cast<GLsizei>(indices.size());
        glGenVertexArrays(1, &m.vao);
        glGenBuffers(1, &m.vbo);
        glGenBuffers(1, &m.ebo);

        glBindVertexArray(m.vao);
        glBindBuffer(GL_ARRAY_BUFFER, m.vbo);
        glBufferData(GL_ARRAY_BUFFER, verts.size() * sizeof(float), verts.data(), GL_STATIC_DRAW);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m.ebo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, indices.size() * sizeof(unsigned int), indices.data(), GL_STATIC_DRAW);

        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), (void*)0);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), (void*)(3 * sizeof(float)));
        glEnableVertexAttribArray(1);
        glBindVertexArray(0);
        return m;
    }

    inline Mesh createBox() {
        static const float raw[] = {
            -0.5f,-0.5f,-0.5f,  0, 0,-1,   0.5f,-0.5f,-0.5f,  0, 0,-1,   0.5f, 0.5f,-0.5f,  0, 0,-1,
             0.5f, 0.5f,-0.5f,  0, 0,-1,  -0.5f, 0.5f,-0.5f,  0, 0,-1,  -0.5f,-0.5f,-0.5f,  0, 0,-1,
            -0.5f,-0.5f, 0.5f,  0, 0, 1,   0.5f,-0.5f, 0.5f,  0, 0, 1,   0.5f, 0.5f, 0.5f,  0, 0, 1,
             0.5f, 0.5f, 0.5f,  0, 0, 1,  -0.5f, 0.5f, 0.5f,  0, 0, 1,  -0.5f,-0.5f, 0.5f,  0, 0, 1,
            -0.5f, 0.5f, 0.5f, -1, 0, 0,  -0.5f, 0.5f,-0.5f, -1, 0, 0,  -0.5f,-0.5f,-0.5f, -1, 0, 0,
            -0.5f,-0.5f,-0.5f, -1, 0, 0,  -0.5f,-0.5f, 0.5f, -1, 0, 0,  -0.5f, 0.5f, 0.5f, -1, 0, 0,
             0.5f, 0.5f, 0.5f,  1, 0, 0,   0.5f, 0.5f,-0.5f,  1, 0, 0,   0.5f,-0.5f,-0.5f,  1, 0, 0,
             0.5f,-0.5f,-0.5f,  1, 0, 0,   0.5f,-0.5f, 0.5f,  1, 0, 0,   0.5f, 0.5f, 0.5f,  1, 0, 0,
            -0.5f,-0.5f,-0.5f,  0,-1, 0,   0.5f,-0.5f,-0.5f,  0,-1, 0,   0.5f,-0.5f, 0.5f,  0,-1, 0,
             0.5f,-0.5f, 0.5f,  0,-1, 0,  -0.5f,-0.5f, 0.5f,  0,-1, 0,  -0.5f,-0.5f,-0.5f,  0,-1, 0,
            -0.5f, 0.5f,-0.5f,  0, 1, 0,   0.5f, 0.5f,-0.5f,  0, 1, 0,   0.5f, 0.5f, 0.5f,  0, 1, 0,
             0.5f, 0.5f, 0.5f,  0, 1, 0,  -0.5f, 0.5f, 0.5f,  0, 1, 0,  -0.5f, 0.5f,-0.5f,  0, 1, 0
        };
        std::vector<float> v(raw, raw + sizeof(raw) / sizeof(float));
        std::vector<unsigned int> idx(36);
        for (unsigned int i = 0; i < 36; ++i) idx[i] = i;
        return uploadMesh(v, idx);
    }

    inline Mesh createSphere(int stacks = 28, int slices = 40) {
        std::vector<float> v;
        std::vector<unsigned int> idx;
        for (int i = 0; i <= stacks; ++i) {
            float phi = PI * static_cast<float>(i) / stacks;
            for (int j = 0; j <= slices; ++j) {
                float theta = 2.0f * PI * static_cast<float>(j) / slices;
                float nx = std::sin(phi) * std::cos(theta);
                float ny = std::cos(phi);
                float nz = std::sin(phi) * std::sin(theta);
                v.insert(v.end(), { nx * 0.5f, ny * 0.5f, nz * 0.5f, nx, ny, nz });
            }
        }
        for (int i = 0; i < stacks; ++i) {
            for (int j = 0; j < slices; ++j) {
                unsigned int first = static_cast<unsigned int>(i * (slices + 1) + j);
                unsigned int second = first + slices + 1;
                idx.insert(idx.end(), { first, second, first + 1, second, second + 1, first + 1 });
            }
        }
        return uploadMesh(v, idx);
    }

    inline Mesh createCylinder(int segments = 36, float topR = 0.5f, float botR = 0.5f) {
        std::vector<float> v;
        std::vector<unsigned int> idx;

        for (int i = 0; i <= segments; ++i) {
            float a = 2.0f * PI * static_cast<float>(i) / segments;
            float ca = std::cos(a), sa = std::sin(a);
            glm::vec3 n = glm::normalize(glm::vec3(ca, botR - topR, sa));
            v.insert(v.end(), { topR * ca,  0.5f, topR * sa, n.x, n.y, n.z });
            v.insert(v.end(), { botR * ca, -0.5f, botR * sa, n.x, n.y, n.z });
        }
        for (int i = 0; i < segments; ++i) {
            unsigned int base = static_cast<unsigned int>(i * 2);
            idx.insert(idx.end(), { base, base + 1, base + 2, base + 1, base + 3, base + 2 });
        }

        unsigned int topCenter = static_cast<unsigned int>(v.size() / 6);
        v.insert(v.end(), { 0.0f, 0.5f, 0.0f, 0.0f, 1.0f, 0.0f });
        for (int i = 0; i <= segments; ++i) {
            float a = 2.0f * PI * static_cast<float>(i) / segments;
            v.insert(v.end(), { topR * std::cos(a), 0.5f, topR * std::sin(a), 0.0f, 1.0f, 0.0f });
        }
        for (int i = 0; i < segments; ++i) {
            idx.insert(idx.end(), { topCenter, topCenter + 1 + i + 1, topCenter + 1 + i });
        }

        unsigned int botCenter = static_cast<unsigned int>(v.size() / 6);
        v.insert(v.end(), { 0.0f, -0.5f, 0.0f, 0.0f, -1.0f, 0.0f });
        for (int i = 0; i <= segments; ++i) {
            float a = 2.0f * PI * static_cast<float>(i) / segments;
            v.insert(v.end(), { botR * std::cos(a), -0.5f, botR * std::sin(a), 0.0f, -1.0f, 0.0f });
        }
        for (int i = 0; i < segments; ++i) {
            idx.insert(idx.end(), { botCenter, botCenter + 1 + i, botCenter + 1 + i + 1 });
        }
        return uploadMesh(v, idx);
    }

    inline Mesh createCone(int segments = 32) {
        return createCylinder(segments, 0.005f, 0.5f);
    }

    inline Mesh createTorus(int majorSegs = 60, int minorSegs = 18, float majorR = 0.5f, float minorR = 0.045f) {
        std::vector<float> v;
        std::vector<unsigned int> idx;
        for (int i = 0; i <= majorSegs; ++i) {
            float u = 2.0f * PI * static_cast<float>(i) / majorSegs;
            float cu = std::cos(u), su = std::sin(u);
            for (int j = 0; j <= minorSegs; ++j) {
                float w = 2.0f * PI * static_cast<float>(j) / minorSegs;
                float cw = std::cos(w), sw = std::sin(w);
                float r = majorR + minorR * cw;
                v.insert(v.end(), { r * cu, minorR * sw, r * su, cw * cu, sw, cw * su });
            }
        }
        for (int i = 0; i < majorSegs; ++i) {
            for (int j = 0; j < minorSegs; ++j) {
                unsigned int a = static_cast<unsigned int>(i * (minorSegs + 1) + j);
                unsigned int b = a + minorSegs + 1;
                idx.insert(idx.end(), { a, b, a + 1, b, b + 1, a + 1 });
            }
        }
        return uploadMesh(v, idx);
    }

} // namespace MeshBuilder

struct MeshLibrary {
    Mesh box;
    Mesh sphere;
    Mesh cylinder;
    Mesh taperedTorso;
    Mesh arenaDisc;
    Mesh octagon;
    Mesh cone;
    Mesh torus;
    GLuint emptyVao = 0;

    void init() {
        box = MeshBuilder::createBox();
        sphere = MeshBuilder::createSphere(28, 40);
        cylinder = MeshBuilder::createCylinder(36, 0.5f, 0.5f);
        taperedTorso = MeshBuilder::createCylinder(28, 0.55f, 0.38f);
        arenaDisc = MeshBuilder::createCylinder(72, 0.5f, 0.52f);
        octagon = MeshBuilder::createCylinder(8, 0.5f, 0.51f);
        cone = MeshBuilder::createCone(32);
        torus = MeshBuilder::createTorus(60, 18, 0.5f, 0.045f);
        glGenVertexArrays(1, &emptyVao);
    }

    void destroy() {
        box.destroy();
        sphere.destroy();
        cylinder.destroy();
        taperedTorso.destroy();
        arenaDisc.destroy();
        octagon.destroy();
        cone.destroy();
        torus.destroy();
        if (emptyVao) glDeleteVertexArrays(1, &emptyVao);
        emptyVao = 0;
    }
};

struct SparkParticle {
    glm::vec3 pos;
    glm::vec3 vel;
    glm::vec3 color;
    float life;
    float maxLife;
    float size;
};

class ParticleSystem {
public:
    void spawnBurst(const glm::vec3& origin, const glm::vec3& color, int count = 20, float speed = 6.0f) {
        for (int i = 0; i < count; ++i) {
            float rx = (static_cast<float>(std::rand() % 200) / 100.0f) - 1.0f;
            float ry = (static_cast<float>(std::rand() % 140) / 100.0f) + 0.15f;
            float rz = (static_cast<float>(std::rand() % 200) / 100.0f) - 1.0f;
            glm::vec3 dir = glm::normalize(glm::vec3(rx, ry, rz));
            float spd = speed * (0.4f + static_cast<float>(std::rand() % 100) / 120.0f);
            float maxL = 0.28f + static_cast<float>(std::rand() % 100) / 260.0f;
            particles_.push_back({ origin, dir * spd, color, maxL, maxL, 0.07f });
        }
    }

    void update(float dt) {
        for (auto& p : particles_) {
            p.life -= dt;
            p.vel.y -= 12.0f * dt;
            p.pos += p.vel * dt;
            if (p.pos.y < 0.04f) {
                p.pos.y = 0.04f;
                p.vel.y *= -0.45f;
            }
        }
        particles_.erase(
            std::remove_if(particles_.begin(), particles_.end(),
                [](const SparkParticle& p) { return p.life <= 0.0f; }),
            particles_.end());
    }

    void draw(GLuint shaderProg, const Mesh& sparkMesh) const {
        for (const auto& p : particles_) {
            float fade = std::max(0.0f, p.life / p.maxLife);
            glm::mat4 m = glm::scale(glm::translate(glm::mat4(1.0f), p.pos), glm::vec3(p.size * fade));
            glUniformMatrix4fv(glGetUniformLocation(shaderProg, "uModel"), 1, GL_FALSE, glm::value_ptr(m));
            glUniform3fv(glGetUniformLocation(shaderProg, "uBaseColor"), 1, glm::value_ptr(p.color));
            glm::vec3 em = p.color * (3.2f * fade);
            glUniform3fv(glGetUniformLocation(shaderProg, "uEmissive"), 1, glm::value_ptr(em));
            glUniform1f(glGetUniformLocation(shaderProg, "uMetallic"), 0.0f);
            glUniform1f(glGetUniformLocation(shaderProg, "uRoughness"), 0.2f);
            glUniform3fv(glGetUniformLocation(shaderProg, "uRimColor"), 1, glm::value_ptr(p.color));
            glUniform1i(glGetUniformLocation(shaderProg, "uMaterialType"), 0);
            sparkMesh.draw();
        }
    }

private:
    std::vector<SparkParticle> particles_;
};