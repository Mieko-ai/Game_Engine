#version 330 core

uniform sampler2DArray uTexArray;   // Texture-Array an TEXTURE0 binden
uniform bool           uUseTexture; // Host schaltet Texturpfad an/aus
uniform int            uLayerMap[32]; // Slot → absoluter Layer (für Multi-Material-Meshes)
uniform int            uMaterialAlphaMode; // -1 = legacy, 0 = OPAQUE, 1 = MASK, 2 = BLEND
uniform float          uAlphaCutoff;
uniform bool           uManualSrgbOutput; // glTF fallback for non-sRGB framebuffers

uniform vec3  uFogColor;
uniform float uFogStart;
uniform float uFogEnd;
uniform vec3  uFogHaze; // x = Start, y = 1/(End-Start), z = Sättigung (0 = aus)

in vec2 vUV;
in vec4 vTint;          // per-Instance Tint (RGBA)
flat in int vLayer;     // Instanz-Layer (Fallback)
flat in int vFaceSlot;  // Vertex-Slot (-1 = Fallback auf vLayer)
in vec3 vRelPos;

out vec4 FragColor;

vec3 linearToSrgb(vec3 color)
{
    color = max(color, vec3(0.0));
    vec3 low  = color * 12.92;
    vec3 high = 1.055 * pow(color, vec3(1.0 / 2.4)) - 0.055;
    vec3 useLow = 1.0 - step(vec3(0.0031308), color);
    return mix(high, low, useLow);
}

void main()
{
    vec4 finalColor = vTint;

    if (uUseTexture) {
        int realLayer = (vFaceSlot >= 0) ? uLayerMap[vFaceSlot] : vLayer;
        vec4 texColor = texture(uTexArray, vec3(vUV, realLayer));
        finalColor *= texColor;
    }

    if (uMaterialAlphaMode == 1 && finalColor.a < uAlphaCutoff)
        discard;
    if (uMaterialAlphaMode == 0 || uMaterialAlphaMode == 1)
        finalColor.a = 1.0;
    else if (finalColor.a <= 0.0)
        discard;

    // Distanz-Fog — gleiche Formel wie im Chunk-Pass, damit Entities identisch ausblenden.
    float dist = length(vRelPos);
    float haze = clamp((dist - uFogHaze.x) * uFogHaze.y, 0.0, 1.0) * uFogHaze.z;
    float fern = clamp((dist - uFogStart) / (uFogEnd - uFogStart), 0.0, 1.0);
    float fog  = 1.0 - (1.0 - haze) * (1.0 - fern);
    finalColor.rgb = mix(finalColor.rgb, uFogColor, fog);

    if (uManualSrgbOutput)
        finalColor.rgb = linearToSrgb(finalColor.rgb);

    FragColor = finalColor;
}
