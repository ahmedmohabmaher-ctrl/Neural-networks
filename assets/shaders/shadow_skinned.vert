#version 330 core
layout (location = 0) in vec3  aPos;
layout (location = 3) in ivec4 aBoneIDs;
layout (location = 4) in vec4  aWeights;

const int MAX_BONES = 100;
uniform mat4 uModel;
uniform mat4 uLightSpaceMatrix;
uniform mat4 uBones[MAX_BONES];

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
    gl_Position = uLightSpaceMatrix * uModel * skinMat * vec4(aPos, 1.0);
}