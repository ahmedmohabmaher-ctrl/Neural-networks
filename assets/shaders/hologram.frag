#version 330 core
in vec3 vWorldPos;
in vec3 vWorldNormal;

uniform vec3 uCameraPos;
uniform float uTime;
uniform vec3 uHoloColor;    // Default cyan: vec3(0.05, 0.85, 1.0)
uniform float uInstability;

out vec4 FragColor;

void main() {
    vec3 viewDir = normalize(uCameraPos - vWorldPos);
    vec3 normal  = normalize(vWorldNormal);

    // Fresnel rim transparency (glowing edges, translucent core)
    float fresnel = pow(1.0 - clamp(abs(dot(viewDir, normal)), 0.0, 1.0), 2.4);

    // Animated horizontal scanlines
    float scanline = 0.5 + 0.5 * sin(vWorldPos.y * 45.0 - uTime * 7.5);
    scanline = mix(0.65, 1.15, scanline);

    // Subtle system flicker
    float flicker = 0.92 + 0.08 * sin(uTime * 31.0) * sin(uTime * 13.0);
    flicker -= uInstability * 0.15 * step(0.7, fract(sin(uTime * 50.0) * 100.0));

    vec3 color = uHoloColor * (0.45 + fresnel * 1.4) * scanline * flicker;
    float alpha = clamp(0.22 + fresnel * 0.72, 0.15, 0.95) * scanline;

    FragColor = vec4(color, alpha);
}