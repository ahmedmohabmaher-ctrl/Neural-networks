#version 330 core
in vec3 vWorldPos;
in vec3 vNormal;
in vec4 vLightSpacePos;

out vec4 FragColor;

uniform sampler2D uShadowMap;
uniform vec3  uCameraPos;
uniform float uTime;
uniform int   uArenaStyle;

uniform vec3  uBaseColor;
uniform vec3  uEmissive;
uniform float uMetallic;
uniform float uRoughness;
uniform vec3  uRimColor;
uniform int   uMaterialType; // 0=prop/metal/fan, 1=arena floor, 2=building/ruin

uniform vec3  uHoloColor;
uniform vec3  uAccentSecondary;
uniform vec3  uFloorDark;
uniform vec3  uFloorLight;
uniform vec3  uFogColor;
uniform vec3  uSkyTop;
uniform vec3  uKeyLightColor;
uniform vec3  uSunDir;

uniform vec3  uHitLightPos;
uniform vec3  uHitLightColor;
uniform float uHitLightPower;

uniform int   uDrawShadows;
uniform vec3  uPlayerPos;
uniform vec3  uEnemyPos;

const float PI = 3.14159265359;

// Fast procedural noise for micro-detail, puddles & stone
float hash21(vec2 p) {
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}

float noise2D(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    float a = hash21(i);
    float b = hash21(i + vec2(1.0, 0.0));
    float c = hash21(i + vec2(0.0, 1.0));
    float d = hash21(i + vec2(1.0, 1.0));
    return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
}

float fbm(vec2 p) {
    float v = 0.0;
    float a = 0.5;
    mat2 rot = mat2(0.80, -0.60, 0.60, 0.80);
    for (int i = 0; i < 4; ++i) {
        v += a * noise2D(p);
        p = rot * p * 2.03;
        a *= 0.5;
    }
    return v;
}

vec3 toLinear(vec3 c) {
    return pow(max(c, vec3(0.0)), vec3(2.2));
}

// Cook-Torrance GGX PBR terms
float DistributionGGX(vec3 N, vec3 H, float roughness) {
    float a  = roughness * roughness;
    float a2 = a * a;
    float NdotH  = max(dot(N, H), 0.0);
    float NdotH2 = NdotH * NdotH;
    float denom  = (NdotH2 * (a2 - 1.0) + 1.0);
    return a2 / max(PI * denom * denom, 0.0001);
}

float GeometrySchlickGGX(float NdotV, float roughness) {
    float r = (roughness + 1.0);
    float k = (r * r) / 8.0;
    return NdotV / max(NdotV * (1.0 - k) + k, 0.0001);
}

float GeometrySmith(vec3 N, vec3 V, vec3 L, float roughness) {
    return GeometrySchlickGGX(max(dot(N, V), 0.0), roughness) *
           GeometrySchlickGGX(max(dot(N, L), 0.0), roughness);
}

vec3 fresnelSchlick(float cosTheta, vec3 F0) {
    return F0 + (1.0 - F0) * pow(clamp(1.0 - cosTheta, 0.0, 1.0), 5.0);
}

vec3 fresnelSchlickRoughness(float cosTheta, vec3 F0, float roughness) {
    return F0 + (max(vec3(1.0 - roughness), F0) - F0) * pow(clamp(1.0 - cosTheta, 0.0, 1.0), 5.0);
}

// 16-sample Poisson Disk Soft PCF Shadow
float calcSoftShadow(vec4 lightSpacePos, vec3 N, vec3 L) {
    vec3 proj = lightSpacePos.xyz / max(lightSpacePos.w, 0.0001);
    proj = proj * 0.5 + 0.5;
    if (proj.z > 1.0 || proj.x < 0.0 || proj.x > 1.0 || proj.y < 0.0 || proj.y > 1.0) {
        return 1.0;
    }

    float bias = max(0.0022 * (1.0 - dot(N, L)), 0.0007);
    vec2 texelSize = 1.0 / vec2(textureSize(uShadowMap, 0));

    const vec2 poisson[16] = vec2[16](
        vec2(-0.9420, -0.3990), vec2( 0.9455, -0.7689), vec2(-0.0941, -0.9293), vec2( 0.3449,  0.2938),
        vec2(-0.9158,  0.4577), vec2(-0.8154, -0.8791), vec2(-0.3827,  0.2767), vec2( 0.9748,  0.7564),
        vec2( 0.4432, -0.9751), vec2( 0.5374, -0.4737), vec2(-0.2649, -0.4189), vec2( 0.7919,  0.1909),
        vec2(-0.2418,  0.9970), vec2(-0.8140,  0.9143), vec2( 0.1998,  0.7864), vec2( 0.1438, -0.1410)
    );

    // Subtle per-pixel rotation to remove shadow banding
    float angle = hash21(floor(gl_FragCoord.xy)) * 6.28318;
    float s = sin(angle), c = cos(angle);
    mat2 rot = mat2(c, -s, s, c);

    float vis = 0.0;
    for (int i = 0; i < 16; ++i) {
        vec2 off = (rot * poisson[i]) * texelSize * 2.1;
        float closestDepth = texture(uShadowMap, proj.xy + off).r;
        vis += (proj.z - bias > closestDepth) ? 0.0 : 1.0;
    }
    return vis / 16.0;
}

// Procedural IBL reflection approximation for glossy puddles, chrome & cage steel
vec3 sampleEnvReflection(vec3 R, float roughness, vec3 skyTopLin, vec3 fogLin, vec3 pCol, vec3 sCol) {
    float up = clamp(R.y * 0.5 + 0.5, 0.0, 1.0);
    vec3 skyGrad = mix(fogLin * 0.45, skyTopLin * 1.45, smoothstep(0.35, 0.92, up));

    // Add sharp reflections of arena stadium lights / neon signage
    float specFocus = mix(24.0, 2.5, roughness);
    vec3 sunDir = normalize(uSunDir);
    float sunRef = pow(max(dot(R, sunDir), 0.0), specFocus);
    vec3 neonL = normalize(vec3(-0.75, 0.35, -0.55));
    vec3 neonR = normalize(vec3( 0.75, 0.35, -0.55));
    float neonRefL = pow(max(dot(R, neonL), 0.0), specFocus * 0.6);
    float neonRefR = pow(max(dot(R, neonR), 0.0), specFocus * 0.6);

    vec3 env = skyGrad + toLinear(uKeyLightColor) * sunRef * (1.2 - roughness * 0.8);
    env += pCol * neonRefL * (0.95 - roughness * 0.65);
    env += sCol * neonRefR * (0.95 - roughness * 0.65);
    return env;
}

vec3 evalDirectLight(vec3 N, vec3 V, vec3 L, vec3 radiance, vec3 albedo, float metallic, float roughness, vec3 F0) {
    vec3 H = normalize(V + L);
    float NdotL = max(dot(N, L), 0.0);
    if (NdotL <= 0.0001) return vec3(0.0);

    float NDF = DistributionGGX(N, H, roughness);
    float G   = GeometrySmith(N, V, L, roughness);
    vec3  F   = fresnelSchlick(max(dot(H, V), 0.0), F0);

    vec3 spec = (NDF * G * F) / max(4.0 * max(dot(N, V), 0.0) * NdotL, 0.001);
    vec3 kD   = (vec3(1.0) - F) * (1.0 - metallic);
    return (kD * albedo / PI + spec) * radiance * NdotL;
}

void main() {
    vec3 N = normalize(vNormal);
    vec3 V = normalize(uCameraPos - vWorldPos);

    vec3 primaryLin   = toLinear(uHoloColor);
    vec3 secondaryLin = toLinear(uAccentSecondary);
    vec3 skyTopLin    = toLinear(uSkyTop);
    vec3 fogLin       = toLinear(uFogColor);

    vec3  albedo    = toLinear(uBaseColor);
    vec3  emissive  = uEmissive;
    float metallic  = clamp(uMetallic, 0.0, 1.0);
    float roughness = clamp(uRoughness, 0.05, 0.98);

    // =========================================================================
    // PROCEDURAL MODERN MATERIALS (FLOOR & ARCHITECTURAL FACADES)
    // =========================================================================
    if (uMaterialType == 1) {
        vec2 p = vWorldPos.xz;
        float distC = length(p);
        vec3 darkLin  = toLinear(uFloorDark);
        vec3 lightLin = toLinear(uFloorLight);

        if (uArenaStyle == 0) {
            // MMA OCTAGON: Dark charcoal tactical canvas + scuff micro-detail + glowing ring lines
            float weave = fbm(p * 3.8) * 0.55 + noise2D(p * 24.0) * 0.45;
            float scuff = smoothstep(0.45, 0.85, fbm(p * 1.1 + 3.7));
            albedo = mix(darkLin * 0.42, lightLin * 0.58, weave);
            albedo = mix(albedo, albedo * 0.72, scuff * 0.45);
            roughness = mix(0.58, 0.82, weave);
            metallic  = 0.06;

            // Subtle geometric tactical panel seams
            vec2 grid = abs(fract(p * 0.35 - 0.5) - 0.5) / 0.35;
            float seam = 1.0 - smoothstep(0.015, 0.055, min(grid.x, grid.y));
            albedo *= (1.0 - seam * 0.28);

            // Crisp glowing championship octagon rings & center emblem
            float outerRing = smoothstep(0.11, 0.02, abs(distC - 7.6));
            float innerRing = smoothstep(0.08, 0.015, abs(distC - 2.8));
            float centerCross = (smoothstep(0.06, 0.01, abs(p.x)) + smoothstep(0.06, 0.01, abs(p.y))) * step(distC, 2.8) * step(0.85, distC);
            emissive += primaryLin   * outerRing * 1.45;
            emissive += secondaryLin * (innerRing * 1.35 + centerCross * 0.75);

            // Micro canvas bump perturbation
            float bX = noise2D(p * 18.0 + vec2(0.08, 0.0)) - noise2D(p * 18.0 - vec2(0.08, 0.0));
            float bZ = noise2D(p * 18.0 + vec2(0.0, 0.08)) - noise2D(p * 18.0 - vec2(0.0, 0.08));
            N = normalize(N + vec3(bX, 0.0, bZ) * 0.14);
        }
        else if (uArenaStyle == 1) {
            // EMERALD JUNGLE: Ancient carved temple stone floor + moss & damp dirt
            float nLarge = fbm(p * 0.45);
            float nFine  = fbm(p * 3.2);
            vec2 tileUV  = fract(p * 0.55);
            float grout  = 1.0 - smoothstep(0.02, 0.06, min(min(tileUV.x, 1.0 - tileUV.x), min(tileUV.y, 1.0 - tileUV.y)));
            float templeZone = smoothstep(10.5, 6.5, distC);

            vec3 stoneCol = vec3(0.08, 0.095, 0.085) * (0.75 + 0.5 * nFine);
            vec3 mossCol  = mix(darkLin * 0.65, lightLin * 0.75, nLarge);
            albedo = mix(mossCol, stoneCol, templeZone * (0.85 - grout * 0.55));
            albedo = mix(albedo, vec3(0.03, 0.09, 0.03), grout * templeZone * 0.75);
            roughness = mix(0.86, 0.52, templeZone * (1.0 - grout));

            // Glowing ancient rune circle
            float rune = smoothstep(0.09, 0.02, abs(distC - 5.2)) * (0.65 + 0.35 * sin(atan(p.y, p.x) * 12.0 + uTime * 1.5));
            emissive += primaryLin * rune * 1.1;

            float bX = fbm(p * 3.5 + vec2(0.06, 0.0)) - fbm(p * 3.5 - vec2(0.06, 0.0));
            float bZ = fbm(p * 3.5 + vec2(0.0, 0.06)) - fbm(p * 3.5 - vec2(0.0, 0.06));
            N = normalize(N + vec3(bX, 0.0, bZ) * 0.24);
        }
        else if (uArenaStyle == 2) {
            // MIDNIGHT STREETS: Rain-slicked asphalt with glossy reflective puddles & neon lane stripes
            float asphaltGrain = noise2D(p * 26.0) * 0.5 + fbm(p * 4.5) * 0.5;
            float puddleNoise  = fbm(p * 0.32 + vec2(1.4, -2.1));
            float puddleMask   = smoothstep(0.50, 0.62, puddleNoise);

            albedo = mix(vec3(0.015, 0.017, 0.024), vec3(0.042, 0.046, 0.058), asphaltGrain);
            albedo *= mix(1.0, 0.52, puddleMask); // Wet darkening inside puddles

            // Crisp road center dashes & neon crosswalk glow
            float centerDash = smoothstep(0.14, 0.06, abs(p.x)) * step(0.45, fract(p.y * 0.22));
            float curbGlow   = smoothstep(0.12, 0.02, abs(abs(p.x) - 9.2));
            albedo   = mix(albedo, vec3(0.55, 0.42, 0.08), centerDash * 0.75);
            emissive += mix(primaryLin, secondaryLin, step(0.0, p.x)) * curbGlow * 1.3;

            // Mirror-like puddles vs gritty dry asphalt
            roughness = mix(0.76, 0.06, puddleMask);
            metallic  = mix(0.06, 0.38, puddleMask);

            // Subtle rain ripple normals inside puddles
            float ripple = sin(length(fract(p * 0.7) - 0.5) * 28.0 - uTime * 6.5) * 0.025 * puddleMask;
            float gritX  = (noise2D(p * 22.0 + vec2(0.05, 0.0)) - noise2D(p * 22.0 - vec2(0.05, 0.0))) * (1.0 - puddleMask);
            float gritZ  = (noise2D(p * 22.0 + vec2(0.0, 0.05)) - noise2D(p * 22.0 - vec2(0.0, 0.05))) * (1.0 - puddleMask);
            N = normalize(N + vec3(gritX * 0.22 + ripple, 0.0, gritZ * 0.22 - ripple));
        }
        else {
            // GOLDEN FIELD: Sunlit meadow grass + worn dirt fighting ring
            float grassM = fbm(p * 0.38 + vec2(uTime * 0.03, 0.0));
            float blade  = noise2D(p * 14.0);
            float dirtRing = smoothstep(7.8, 5.2, distC);

            vec3 lushGrass = mix(darkLin * 0.65, lightLin * 0.85, grassM * 0.7 + blade * 0.3);
            vec3 warmDirt  = vec3(0.18, 0.13, 0.075) * (0.75 + 0.5 * fbm(p * 2.4));
            albedo = mix(lushGrass, warmDirt, dirtRing * 0.72);
            roughness = mix(0.88, 0.74, dirtRing);

            float bX = noise2D(p * 12.0 + vec2(0.07, 0.0)) - noise2D(p * 12.0 - vec2(0.07, 0.0));
            float bZ = noise2D(p * 12.0 + vec2(0.0, 0.07)) - noise2D(p * 12.0 - vec2(0.0, 0.07));
            N = normalize(N + vec3(bX, 0.0, bZ) * 0.20);
        }
    }
    else if (uMaterialType == 2) {
        // ARCHITECTURAL FACADES (Cyberpunk Skyscrapers or Carved Temple Ruins)
        vec2 uv = abs(N.x) > 0.5 ? vWorldPos.zy : vWorldPos.xy;
        if (uArenaStyle == 2) {
            vec2 winCell = floor(uv * vec2(0.65, 0.85));
            vec2 winF    = fract(uv * vec2(0.65, 0.85));
            float frame  = step(0.16, winF.x) * step(winF.x, 0.84) * step(0.22, winF.y) * step(winF.y, 0.78);
            float rnd    = hash21(winCell);
            float lit    = step(0.52, rnd) * frame * step(1.4, vWorldPos.y);

            vec3 winCol  = (rnd > 0.82) ? primaryLin : ((rnd > 0.68) ? secondaryLin : vec3(1.0, 0.78, 0.48));
            albedo    = mix(vec3(0.025, 0.028, 0.045), vec3(0.05, 0.06, 0.09), frame);
            roughness = mix(0.65, 0.12, frame);
            metallic  = mix(0.20, 0.75, frame);
            emissive += winCol * lit * (0.85 + 0.55 * hash21(winCell + 9.2));
        } else {
            float blockN = fbm(uv * 2.5);
            vec2 blkF = fract(uv * vec2(0.9, 1.4));
            float crack = 1.0 - smoothstep(0.02, 0.06, min(blkF.x, blkF.y));
            albedo = albedo * (0.7 + 0.55 * blockN) * (1.0 - crack * 0.45);
            roughness = 0.85;
        }
    }

    // =========================================================================
    // PHYSICALLY-BASED MULTI-LIGHT RIG + SOFT SHADOWS
    // =========================================================================
    vec3 F0 = mix(vec3(0.04), albedo, metallic);
    vec3 L_sun = normalize(uSunDir);
    float shadow = calcSoftShadow(vLightSpacePos, N, L_sun);

    // 1. Primary Sun / Stadium Key Light
    vec3 keyRad = toLinear(uKeyLightColor) * 2.85;
    if (uArenaStyle == 0) {
        // Focused dramatic overhead stadium spotlight cone on the Octagon
        float spot = smoothstep(14.5, 4.5, length(vWorldPos.xz));
        keyRad *= mix(0.45, 1.35, spot);
    }
    vec3 Lo = evalDirectLight(N, V, L_sun, keyRad, albedo, metallic, roughness, F0) * mix(0.22, 1.0, shadow);

    // 2. Dual Arena Accent Rim Lights (gives modern depth & silhouette contrast)
    vec3 L_rim1 = normalize(vec3(-0.75, 0.48, -0.55));
    vec3 L_rim2 = normalize(vec3( 0.75, 0.45, -0.55));
    Lo += evalDirectLight(N, V, L_rim1, primaryLin   * 0.85, albedo, metallic, roughness, F0);
    Lo += evalDirectLight(N, V, L_rim2, secondaryLin * 0.75, albedo, metallic, roughness, F0);

    // 3. Dynamic Combat Impact Point Light (Overdrive, Heavy Hit, Power-Up Pickup)
    if (uHitLightPower > 0.01) {
        vec3  toHit = uHitLightPos - vWorldPos;
        float dist  = length(toHit);
        float atten = uHitLightPower * 6.5 / (1.0 + 0.35 * dist + 0.22 * dist * dist);
        Lo += evalDirectLight(N, V, toHit / max(dist, 0.001), toLinear(uHitLightColor) * atten, albedo, metallic, roughness, F0);
    }

    // 4. Hemisphere Ambient + Procedural Environment IBL Reflections
    vec3 R = reflect(-V, N);
    vec3 F_ibl = fresnelSchlickRoughness(max(dot(N, V), 0.0), F0, roughness);
    vec3 kD_ibl = (vec3(1.0) - F_ibl) * (1.0 - metallic);
    float hemi = N.y * 0.5 + 0.5;
    vec3 ambientDiff = mix(fogLin * 0.22, skyTopLin * 0.48 + vec3(0.03), hemi) * albedo * kD_ibl;
    vec3 envSpec     = sampleEnvReflection(R, roughness, skyTopLin, fogLin, primaryLin, secondaryLin) * F_ibl * (1.0 - roughness * 0.65);

    // 5. Crisp Fresnel Edge Rim Accent
    float fresnelRim = pow(1.0 - max(dot(N, V), 0.0), 4.2);
    vec3 rimGlow = toLinear(uRimColor) * fresnelRim * (uMaterialType == 1 ? 0.12 : 0.35);

    vec3 color = ambientDiff + envSpec + Lo + rimGlow + emissive;

    // 6. Grounded Contact AO Shadows under both Fighters
    if (uDrawShadows == 1 && vWorldPos.y < 0.35) {
        float dP = length(vWorldPos.xz - uPlayerPos.xz);
        float dE = length(vWorldPos.xz - uEnemyPos.xz);
        float aoP = smoothstep(0.28, 1.05, dP);
        float aoE = smoothstep(0.28, 1.05, dE);
        color *= mix(0.32, 1.0, min(aoP, aoE));
    }

    // 7. Smooth Exponential Atmospheric Fog
    float distCam = length(uCameraPos - vWorldPos);
    float fogDensity = (uArenaStyle == 3) ? 0.011 : 0.017;
    float fogFactor  = 1.0 - exp(-pow(distCam * fogDensity, 1.65));
    color = mix(color, fogLin * 0.92, clamp(fogFactor, 0.0, 0.88));

    FragColor = vec4(color, 1.0);
}