#version 330 core

uniform sampler2DArray uTexArray;
uniform bool uUseTexture;
uniform vec3 outlineColorIN;

// ── Beleuchtung (identisch zu fragment_shader_light) ──
const int MAX_LIGHTS = 16;

uniform float uAmbient;
uniform int   uLightCount;
uniform vec2  uLightPos[MAX_LIGHTS];
uniform float uLightRange[MAX_LIGHTS];
uniform float uLightIntensity[MAX_LIGHTS];

in vec2 vUV;
in vec4 vTint;
flat in int vLayer;
in vec2 vWorldPos;

out vec4 FragColor;

void main()
{
    vec4 texColor  = texture(uTexArray, vec3(vUV, vLayer));
    float alphaCenter = texColor.a;

    float offset = 1.5 / 64.0;
    float maxNeighbor = 0.0;
    maxNeighbor = max(maxNeighbor, texture(uTexArray, vec3(vUV + vec2( offset,  0.0), vLayer)).a);
    maxNeighbor = max(maxNeighbor, texture(uTexArray, vec3(vUV + vec2(-offset,  0.0), vLayer)).a);
    maxNeighbor = max(maxNeighbor, texture(uTexArray, vec3(vUV + vec2( 0.0,  offset), vLayer)).a);
    maxNeighbor = max(maxNeighbor, texture(uTexArray, vec3(vUV + vec2( 0.0, -offset), vLayer)).a);

    vec4 baseColor    = texColor * vTint;
    vec4 outlineColor = vec4(outlineColorIN, 1.0);

    vec4 color;
    if (alphaCenter > 0.1) {
        color = baseColor;
    } else if (maxNeighbor > 0.1) {
        color = outlineColor;
    } else {
        discard;
    }

    // ── Licht: Helligkeit 0→1 innerhalb des Radius, immer Graustufen ──
    float brightness = uAmbient;

    for (int i = 0; i < uLightCount; i++) {
        if (uLightRange[i] <= 0.0) continue;
        float dist  = distance(vWorldPos, uLightPos[i]);
        float atten = clamp(1.0 - dist / uLightRange[i], 0.0, 1.0);
        atten *= atten;
        brightness = max(brightness, atten * uLightIntensity[i]);
    }

    brightness = clamp(brightness, 0.0, 1.0);

    float gray = dot(color.rgb, vec3(0.299, 0.587, 0.114));
    FragColor = vec4(vec3(gray) * brightness, color.a);
}
