#version 330 core

uniform sampler2DArray uTexArray;   // Texture-Array an TEXTURE0 binden
uniform bool           uUseTexture; // Host schaltet Texturpfad an/aus
uniform int            uLayerMap[32]; // Slot → absoluter Layer (für Multi-Material-Meshes)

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

void main()
{
    vec4 finalColor = vTint;

    if (uUseTexture) {
        int realLayer = (vFaceSlot >= 0) ? uLayerMap[vFaceSlot] : vLayer;
        vec4 texColor = texture(uTexArray, vec3(vUV, realLayer));
        finalColor *= texColor;
    }

    if (finalColor.a <= 0.0)
        discard;

    // Distanz-Fog — gleiche Formel wie im Chunk-Pass, damit Entities identisch ausblenden.
    float dist = length(vRelPos);
    float haze = clamp((dist - uFogHaze.x) * uFogHaze.y, 0.0, 1.0) * uFogHaze.z;
    float fern = clamp((dist - uFogStart) / (uFogEnd - uFogStart), 0.0, 1.0);
    float fog  = 1.0 - (1.0 - haze) * (1.0 - fern);
    finalColor.rgb = mix(finalColor.rgb, uFogColor, fog);

    FragColor = finalColor;
}
