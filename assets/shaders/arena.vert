#version 330 core
layout (location = 0) in vec3 aPos;
layout (location = 1) in vec3 aNormal;

uniform mat4 uModel;
uniform mat4 uView;
uniform mat4 uProjection;
uniform mat4 uLightSpaceMatrix;

out vec3 vWorldPos;
out vec3 vNormal;
out vec4 vLightSpacePos;

void main() {
    vec4 worldPos  = uModel * vec4(aPos, 1.0);
    vWorldPos      = worldPos.xyz;
    mat3 normalMat = transpose(inverse(mat3(uModel)));
    vNormal        = normalize(normalMat * aNormal);
    vLightSpacePos = uLightSpaceMatrix * worldPos;
    gl_Position    = uProjection * uView * worldPos;
}