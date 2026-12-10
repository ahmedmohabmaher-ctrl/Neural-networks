#version 330 core
layout (location = 0) in vec3  aPos;
layout (location = 1) in vec3  aNormal;
layout (location = 2) in vec2  aUV;
layout (location = 3) in ivec4 aBoneIDs;
layout (location = 4) in vec4  aWeights;
layout (location = 5) in vec3  aTangent;

const int MAX_BONES = 100;

uniform mat4 uModel;
uniform mat4 uView;
uniform mat4 uProjection;
uniform mat4 uLightSpaceMatrix;
uniform mat4 uBones[MAX_BONES];

out vec3 vWorldPos;
out vec3 vWorldNormal;
out vec3 vWorldTangent;
out vec2 vUV;
out vec4 vLightSpacePos;

void main() {
    mat4 skinMat = mat4(0.0);
    float totalW = 0.0;
    for (int i = 0; i < 4; ++i) {
        if (aBoneIDs[i] >= 0 && aBoneIDs[i] < MAX_BONES && aWeights[i] > 0.0) {
            skinMat += uBones[aBoneIDs[i]] * aWeights[i];
            totalW  += aWeights[i];
        }
    }
    if (totalW < 0.001) skinMat = mat4(1.0);

    vec4 localPos = skinMat * vec4(aPos, 1.0);
    mat3 skinRot  = mat3(skinMat);
    vec3 localNrm = skinRot * aNormal;
    vec3 localTan = skinRot * aTangent;

    vec4 worldPos  = uModel * localPos;
    mat3 normalMat = mat3(transpose(inverse(uModel)));

    vWorldPos      = worldPos.xyz;
    vWorldNormal   = normalize(normalMat * localNrm);
    vWorldTangent  = normalize(mat3(uModel) * localTan);
    vUV            = aUV;
    vLightSpacePos = uLightSpaceMatrix * worldPos;

    gl_Position = uProjection * uView * worldPos;
}