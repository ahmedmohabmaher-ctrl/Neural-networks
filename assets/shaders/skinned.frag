#version 330 core
in vec3 vWorldPos;
in vec3 vWorldNormal;
in vec3 vWorldTangent;
in vec2 vUV;
in vec4 vLightSpacePos;

uniform sampler2D uDiffuseMap;
uniform sampler2D uShadowMap;
uniform sampler2D uNormalMap;
uniform sampler2D uRoughnessMap;

uniform int   uHasTexture;
uniform int   uHasNormalMap;
uniform int   uHasRoughnessMap;
uniform vec3  uBaseColor;
uniform vec3  uRimColor;
uniform vec3  uCameraPos;
uniform vec3  uHoloColor;
uniform vec3  uKeyLightColor;
uniform vec3  uSkyTop;
uniform vec3  uFogColor;
uniform vec3  uSunDir;
uniform vec3  uHitLightPos;
uniform vec3  uHitLightColor;
uniform float uHitLightPower;
uniform float uHitFlash;
uniform float uSweatLevel;   // 0.0 (dry) -> 1.0 (heavy octagon sweat sheen)
uniform float uDamageLevel;  // 0.0 (fresh) -> 1.0 (heavy bruising / flush)

out vec4 FragColor;

const float PI = 3.14159265;

float hash21(vec2 p) {
    p = fract(p * vec2(127.1, 311.7));
    p += dot(p, p + 34.23);
    return fract(p.x * p.y);
}

float valNoise2D(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(
        mix(hash21(i), hash21(i + vec2(1.0, 0.0)), f.x),
        mix(hash21(i + vec2(0.0, 1.0)), hash21(i + vec2(1.0, 1.0)), f.x),
        f.y
    );
}

float calcShadowPCF(vec4 lightSpacePos, vec3 N, vec3 L) {
    vec3 proj = lightSpacePos.xyz / lightSpacePos.w;
    proj = proj * 0.5 + 0.5;
    if (proj.z > 1.0 || proj.x < 0.0 || proj.x > 1.0 || proj.y < 0.0 || proj.y > 1.0) return 1.0;
    float bias = max(0.004 * (1.0 - dot(N, L)), 0.0012);
    vec2 texel = 1.0 / vec2(textureSize(uShadowMap, 0));
    float lit = 0.0;
    for (int x = -1; x <= 1; ++x) {
        for (int y = -1; y <= 1; ++y) {
            float d = texture(uShadowMap, proj.xy + vec2(x, y) * texel).r;
            lit += (proj.z - bias > d) ? 0.0 : 1.0;
        }
    }
    return mix(0.42, 1.0, lit / 9.0);
}

// Cook-Torrance GGX specular lobe for realistic skin oil, sweat & leather gloves
float ggxSpec(vec3 N, vec3 V, vec3 L, float rough) {
    vec3 H = normalize(V + L);
    float NdotL = max(dot(N, L), 0.0);
    float NdotV = max(dot(N, V), 0.001);
    float NdotH = max(dot(N, H), 0.0);
    float HdotV = max(dot(H, V), 0.0);

    float a  = max(rough * rough, 0.03);
    float a2 = a * a;
    float denom = (NdotH * NdotH * (a2 - 1.0) + 1.0);
    float D = a2 / max(PI * denom * denom, 0.0001);

    float k = ((rough + 1.0) * (rough + 1.0)) / 8.0;
    float G = (NdotV / (NdotV * (1.0 - k) + k)) * (NdotL / (NdotL * (1.0 - k) + k));

    float F = 0.035 + 0.965 * pow(1.0 - HdotV, 5.0);
    return (D * G * F) / max(4.0 * NdotV * NdotL, 0.001) * NdotL;
}

void main() {
    vec3 N = normalize(vWorldNormal);
    vec3 V = normalize(uCameraPos - vWorldPos);

    // Apply tangent-space normal map when provided by realistic models
    if (uHasNormalMap == 1 && length(vWorldTangent) > 0.01) {
        vec3 T = normalize(vWorldTangent - dot(vWorldTangent, N) * N);
        vec3 B = cross(N, T);
        vec3 mapN = texture(uNormalMap, vUV).xyz * 2.0 - 1.0;
        N = normalize(mat3(T, B, N) * mapN);
    } else {
        // Subtle procedural skin/fabric micro-grain when no normal map is baked
        float micro = valNoise2D(vUV * 90.0 + vWorldPos.xy * 18.0) * 0.04;
        N = normalize(N - (dFdx(vWorldPos) * dFdx(micro) + dFdy(vWorldPos) * dFdy(micro)) * 2.2);
    }

    vec4 texSample = (uHasTexture == 1) ? texture(uDiffuseMap, vUV) : vec4(1.0);
    if (texSample.a < 0.25) discard;
    vec3 albedo = pow(max(texSample.rgb, vec3(0.0)), vec3(2.2)) * uBaseColor;

    // Detect skin-like hues to boost subsurface scattering, sweat & realistic bruising
    float skinMask = clamp((albedo.r - albedo.b) * 2.6, 0.0, 1.0) * step(albedo.b, albedo.r);

    // Dynamic UFC fight damage: subtle reddish flush & dark purple bruising on skin as HP drops
    float dmg = clamp(uDamageLevel, 0.0, 1.0);
    if (dmg > 0.15 && skinMask > 0.25) {
        float bruiseNoise = valNoise2D(vWorldPos.xy * 6.5 + vec2(vWorldPos.z * 5.0, 1.3));
        float bruisePatch = smoothstep(0.66 - dmg * 0.28, 0.84 - dmg * 0.18, bruiseNoise);
        vec3 bruiseCol = mix(vec3(0.45, 0.07, 0.12), vec3(0.22, 0.06, 0.18), bruiseNoise);
        albedo = mix(albedo, bruiseCol, bruisePatch * dmg * skinMask * 0.58);
        albedo = mix(albedo, albedo * vec3(1.12, 0.88, 0.84), dmg * skinMask * 0.25);
    }

    // Surface roughness (from texture if present, smoothed dynamically by sweat)
    float baseRough = (uHasRoughnessMap == 1) ? texture(uRoughnessMap, vUV).g : 0.54;
    float sweat = clamp(uSweatLevel, 0.0, 1.0);
    float sweatBeads = smoothstep(0.42, 0.82, valNoise2D(vWorldPos.xy * 26.0 + vWorldPos.zy * 26.0));
    float rough = clamp(mix(baseRough, 0.16, sweat * (0.55 + 0.45 * sweatBeads) * max(skinMask, 0.35)), 0.12, 0.92);

    // Hemisphere IBL ambient lighting
    vec3 skyAmb = mix(vec3(0.30, 0.34, 0.42), uSkyTop * 0.85, 0.55);
    vec3 gndAmb = mix(vec3(0.09, 0.10, 0.13), uFogColor * 0.72, 0.50);
    vec3 color  = albedo * mix(gndAmb, skyAmb, N.y * 0.5 + 0.5);

    // Key Stadium / Sun Light with dual-lobe skin SSS + sweat specular
    vec3 L1 = normalize(uSunDir);
    float shadow = calcShadowPCF(vLightSpacePos, N, L1);

    float NdotL1 = dot(N, L1);
    float wrapDiff = clamp((NdotL1 + 0.26) / 1.26, 0.0, 1.0);
    // Warm reddish subcutaneous scatter along the shadow terminator (signature realistic skin look)
    float sssBand = pow(clamp(1.0 - abs(NdotL1), 0.0, 1.0), 3.0) * (0.24 * skinMask + 0.06);
    vec3 sssTint  = vec3(0.98, 0.32, 0.18) * sssBand;

    // Dual-lobe specular: broad skin oil + sharp wet sweat highlight
    float specBroad = ggxSpec(N, V, L1, max(rough, 0.42)) * 0.55;
    float specWet   = ggxSpec(N, V, L1, min(rough, 0.20)) * (0.35 + sweat * 1.15);
    color += (albedo * wrapDiff + sssTint + vec3(specBroad + specWet)) * uKeyLightColor * 1.45 * shadow;

    // Overhead Arena Broadcast Rim Light (carves realistic muscle silhouettes)
    vec3 L2 = normalize(vec3(0.0, 6.2, -10.5) - vWorldPos);
    float diff2 = max(dot(N, L2), 0.0);
    float spec2 = ggxSpec(N, V, L2, rough) * (0.40 + sweat * 0.65);
    color += (albedo * diff2 * 0.55 + vec3(spec2) * 0.70) * uHoloColor;

    // Dynamic combat impact flash light
    if (uHitLightPower > 0.01) {
        vec3 LH = uHitLightPos - vWorldPos;
        float dH = max(0.35, length(LH));
        color += albedo * uHitLightColor * max(dot(N, LH / dH), 0.0) * uHitLightPower * 3.0 / (1.0 + 0.25 * dH * dH);
    }

    // Grazing wet rim highlight + impact flash
    float fresnel = pow(1.0 - clamp(dot(N, V), 0.0, 1.0), 3.2);
    color += mix(uSkyTop, uRimColor, 0.55) * fresnel * (0.45 + sweat * 0.35);
    color = mix(color, vec3(1.9, 0.32, 0.32), clamp(uHitFlash, 0.0, 0.68));

    float camDist = length(uCameraPos - vWorldPos);
    float fogFactor = 1.0 - exp(-0.00036 * camDist * camDist);
    color = mix(color, uFogColor, clamp(fogFactor, 0.0, 0.72));

    FragColor = vec4(color, 1.0);
}