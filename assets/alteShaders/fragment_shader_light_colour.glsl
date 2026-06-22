#version 330 core

uniform sampler2DArray uTexArray;
uniform bool uUseTexture;
uniform bool uUseGrayscale;

// ── Beleuchtung ──
const int MAX_LIGHTS = 16;

uniform float uAmbient;
uniform int   uLightCount;
uniform vec2  uLightPos[MAX_LIGHTS];
uniform float uLightRange[MAX_LIGHTS];
uniform float uLightIntensity[MAX_LIGHTS];

// ── Varyings ──
in vec2 vUV;
in vec4 vTint;
flat in int vLayer;
in vec2 vWorldPos;

out vec4 FragColor;

void main()
{
    vec4 baseColor = vTint;

    if (uUseTexture) {
        vec4 texColor = texture(uTexArray, vec3(vUV, vLayer));
        baseColor *= texColor;
    }

    if (baseColor.a <= 0.0)
        discard;

    // ── Licht ──
    float brightness = uAmbient;

    for (int i = 0; i < uLightCount; i++) {
        if (uLightRange[i] <= 0.0) continue;

        float dist  = distance(vWorldPos, uLightPos[i]);
        float atten = clamp(1.0 - dist / uLightRange[i], 0.0, 1.0);
        atten *= atten;

        brightness = max(brightness, atten * uLightIntensity[i]);
    }

    brightness = clamp(brightness, 0.0, 1.0);

    // ── Farbe oder Graustufen ──
    vec3 finalColor;

    if (uUseGrayscale) {
        float gray = dot(baseColor.rgb, vec3(0.299, 0.587, 0.114));
        finalColor = vec3(gray) * brightness;
    } else {
        finalColor = baseColor.rgb * brightness;
    }

    FragColor = vec4(finalColor, baseColor.a);
}