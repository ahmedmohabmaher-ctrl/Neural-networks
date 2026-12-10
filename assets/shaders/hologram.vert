#version 330 core
layout (location = 0) in vec3 aPos;
layout (location = 1) in vec3 aNormal;

uniform mat4 uModel;
uniform mat4 uView;
uniform mat4 uProjection;
uniform float uTime;
uniform float uInstability; // 0.0 (stable) to 1.0 (glitching)

out vec3 vWorldPos;
out vec3 vWorldNormal;

float hash(float n) {
    return fract(sin(n) * 43758.5453123);
}

void main() {
    vec3 pos = aPos;

    // Horizontal holographic glitch displacement during instability spikes
    float glitchGate = step(0.92 - uInstability * 0.25, hash(floor(uTime * 15.0) + floor(pos.y * 8.0)));
    pos.x += glitchGate * (hash(uTime) - 0.5) * 0.18 * (0.3 + uInstability);

    vec4 worldPos = uModel * vec4(pos, 1.0);
    vWorldPos = worldPos.xyz;
    vWorldNormal = normalize(mat3(transpose(inverse(uModel))) * aNormal);

    gl_Position = uProjection * uView * worldPos;
}