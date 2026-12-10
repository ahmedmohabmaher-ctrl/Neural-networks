#version 330 core
in vec2 vUV;
out vec4 FragColor;

uniform sampler2D uHdrScene;
uniform vec2 uTexelSize;

vec3 acesFilm(vec3 x) {
    const float a = 2.51;
    const float b = 0.03;
    const float c = 2.43;
    const float d = 0.59;
    const float e = 0.14;
    return clamp((x * (a * x + b)) / (x * (c * x + d) + e), 0.0, 1.0);
}

vec3 extractBright(vec3 c) {
    float br = max(max(c.r, c.g), c.b);
    float knee = smoothstep(0.95, 1.85, br);
    return c * knee;
}

void main() {
    // Subtle lens chromatic aberration only near screen corners
    vec2 fromCenter = vUV - 0.5;
    float edgeDist  = dot(fromCenter, fromCenter);
    vec2 caOffset   = fromCenter * edgeDist * 0.0045;

    vec3 scene;
    scene.r = texture(uHdrScene, clamp(vUV + caOffset, 0.001, 0.999)).r;
    scene.g = texture(uHdrScene, vUV).g;
    scene.b = texture(uHdrScene, clamp(vUV - caOffset, 0.001, 0.999)).b;

    // Dual-Radius Cinematic HDR Bloom (tight bright glow + wide soft halo)
    vec3 bloomTight = vec3(0.0);
    vec3 bloomWide  = vec3(0.0);

    const vec2 dirs[8] = vec2[8](
        vec2( 1.0,  0.0), vec2(-1.0,  0.0), vec2( 0.0,  1.0), vec2( 0.0, -1.0),
        vec2( 0.707,  0.707), vec2(-0.707,  0.707), vec2( 0.707, -0.707), vec2(-0.707, -0.707)
    );

    for (int i = 0; i < 8; ++i) {
        vec2 d = dirs[i] * uTexelSize;
        bloomTight += extractBright(texture(uHdrScene, clamp(vUV + d * 2.5,  0.001, 0.999)).rgb);
        bloomTight += extractBright(texture(uHdrScene, clamp(vUV + d * 5.5,  0.001, 0.999)).rgb) * 0.7;
        bloomWide  += extractBright(texture(uHdrScene, clamp(vUV + d * 11.0, 0.001, 0.999)).rgb);
        bloomWide  += extractBright(texture(uHdrScene, clamp(vUV + d * 18.0, 0.001, 0.999)).rgb) * 0.55;
    }
    vec3 bloom = (bloomTight / 13.6) * 0.42 + (bloomWide / 12.4) * 0.28;

    // Combine linear HDR scene + bloom, apply exposure & ACES Filmic Tone Mapping
    vec3 hdr = (scene + bloom) * 1.12;
    vec3 color = acesFilm(hdr);

    // Subtle modern cinema grade (rich contrast + punchy color without crushing midtones)
    float luma = dot(color, vec3(0.2126, 0.7152, 0.0722));
    color = mix(vec3(luma), color, 1.10);
    color = smoothstep(vec3(0.0), vec3(1.0), mix(color, color * color * (3.0 - 2.0 * color), 0.16));

    // Soft cinema vignette
    float vig = smoothstep(0.95, 0.28, length(fromCenter));
    color *= mix(0.76, 1.0, vig);

    // Linear -> sRGB gamma encode + subtle 8-bit dithering to eliminate sky banding
    color = pow(max(color, vec3(0.0)), vec3(1.0 / 2.2));
    float dither = (fract(sin(dot(gl_FragCoord.xy, vec2(12.9898, 78.233))) * 43758.5453) - 0.5) / 255.0;
    color = clamp(color + dither, 0.0, 1.0);

    FragColor = vec4(color, 1.0);
}