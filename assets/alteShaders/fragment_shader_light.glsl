#version 330 core

// ── Textur ──
uniform sampler2DArray uTexArray;
uniform bool uUseTexture;

// ── Beleuchtung ──
const int MAX_LIGHTS = 16;

uniform float uAmbient;                    // Mindesthelligkeit außerhalb aller Lichter (0.0 = schwarz)
uniform int   uLightCount;
uniform vec2  uLightPos[MAX_LIGHTS];       // Welt-Position
uniform float uLightRange[MAX_LIGHTS];     // Radius: Helligkeit 0 (Rand) → 1 (Zentrum)
uniform float uLightIntensity[MAX_LIGHTS]; // Skalierung der Helligkeit im Zentrum

// ── Varyings ──
in vec2 vUV;
in vec4 vTint;
flat in int vLayer;
in vec2 vWorldPos;

out vec4 FragColor;

void main()
{
    // ── Base-Color ──
    vec4 baseColor = vTint;

    if (uUseTexture) {
        vec4 texColor = texture(uTexArray, vec3(vUV, vLayer));
        baseColor *= texColor;
    }

    if (baseColor.a <= 0.0)
        discard;

    // ── Immer Graustufen ──
    float gray = dot(baseColor.rgb, vec3(0.299, 0.587, 0.114));

    // ── Helligkeit: 0 außerhalb, 0→1 innerhalb des Radius ──
    float brightness = uAmbient;

    for (int i = 0; i < uLightCount; i++) {
        if (uLightRange[i] <= 0.0) continue;
        float dist  = distance(vWorldPos, uLightPos[i]);
        float atten = clamp(1.0 - dist / uLightRange[i], 0.0, 1.0);
        atten *= atten; // weicher Abfall zur Kante
        brightness = max(brightness, atten * uLightIntensity[i]);
    }

    brightness = clamp(brightness, 0.0, 1.0);

    FragColor = vec4(vec3(gray) * brightness, baseColor.a);
}
