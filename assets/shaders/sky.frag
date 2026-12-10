#version 330 core
in vec2 vNDC;
out vec4 FragColor;

uniform vec3  uCamForward;
uniform vec3  uCamRight;
uniform vec3  uCamUp;
uniform float uAspect;
uniform float uFovTan;
uniform float uTime;

uniform vec3  uSkyTop;
uniform vec3  uSkyHorizon;
uniform vec3  uGroundHorizon;
uniform vec3  uSunDir;
uniform vec3  uSunColor;
uniform int   uArenaStyle;

vec3 toLinear(vec3 c) {
    return pow(max(c, vec3(0.0)), vec3(2.2));
}

float hash21(vec2 p) {
    p = fract(p * vec2(127.1, 311.7));
    p += dot(p, p + 34.5);
    return fract(p.x * p.y);
}

float noise2D(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(
        mix(hash21(i), hash21(i + vec2(1.0, 0.0)), f.x),
        mix(hash21(i + vec2(0.0, 1.0)), hash21(i + vec2(1.0, 1.0)), f.x),
        f.y
    );
}

float fbm(vec2 p) {
    float v = 0.0, a = 0.5;
    for (int i = 0; i < 4; ++i) {
        v += a * noise2D(p);
        p *= 2.04;
        a *= 0.5;
    }
    return v;
}

void main() {
    vec3 ray = normalize(
        uCamForward +
        uCamRight * (vNDC.x * uAspect * uFovTan) +
        uCamUp    * (vNDC.y * uFovTan)
    );

    vec3 topLin  = toLinear(uSkyTop);
    vec3 horLin  = toLinear(uSkyHorizon);
    vec3 gndLin  = toLinear(uGroundHorizon);
    vec3 sunLin  = toLinear(uSunColor);
    vec3 sunDir  = normalize(uSunDir);

    float h = ray.y;
    vec3 col;
    if (h >= 0.0) {
        float grad = pow(clamp(h, 0.0, 1.0), 0.52);
        col = mix(horLin, topLin, grad);
    } else {
        col = mix(horLin * 0.7, gndLin * 0.65, clamp(-h * 3.5, 0.0, 1.0));
    }

    // Atmospheric Sun / Moon Scattering Halo
    float sunDot = max(dot(ray, sunDir), 0.0);
    if (uArenaStyle == 1 || uArenaStyle == 3) {
        // Outdoor Sunlight + Soft Animated Volumetric Clouds
        col += sunLin * pow(sunDot, 10.0) * 0.45;
        col += sunLin * smoothstep(0.9985, 0.9997, sunDot) * 4.5;

        if (h > 0.02) {
            vec2 cloudUV = ray.xz / (h + 0.16) * 0.85 + vec2(uTime * 0.015, uTime * 0.008);
            float c = fbm(cloudUV);
            float cloudMask = smoothstep(0.46, 0.78, c) * smoothstep(0.02, 0.25, h);
            vec3 cloudCol = mix(horLin * 1.15, sunLin * 1.45, pow(sunDot, 3.0) * 0.65 + 0.25);
            col = mix(col, cloudCol, cloudMask * 0.58);
        }
    } else {
        // Indoor MMA Stadium & Midnight Streets: Sweeping Volumetric Light Beams + Night Stars
        if (h > 0.05) {
            vec2 starCell = floor(ray.xz / (h + 0.3) * 90.0);
            float star = step(0.994, hash21(starCell)) * smoothstep(0.15, 0.6, h);
            col += vec3(0.9, 0.95, 1.0) * star * (uArenaStyle == 2 ? 0.9 : 0.35);

            // Sweeping arena/city volumetric spotlight cones
            float az = atan(ray.x, -ray.z);
            float beam1 = pow(max(0.0, cos((az - sin(uTime * 0.55) * 0.85) * 3.0)), 22.0);
            float beam2 = pow(max(0.0, cos((az + cos(uTime * 0.42) * 0.95) * 3.0)), 22.0);
            float fadeY = smoothstep(0.02, 0.20, h) * (1.0 - smoothstep(0.45, 0.92, h));
            vec3 bCol1 = (uArenaStyle == 0) ? vec3(0.95, 0.18, 0.28) : vec3(0.98, 0.16, 0.62);
            vec3 bCol2 = (uArenaStyle == 0) ? vec3(0.16, 0.52, 1.00) : vec3(0.08, 0.88, 1.00);
            col += (bCol1 * beam1 + bCol2 * beam2) * fadeY * 0.42;
        }
        // Subtle moon/arena ceiling glow
        col += sunLin * pow(sunDot, 24.0) * 0.35;
    }

    FragColor = vec4(col, 1.0);
}