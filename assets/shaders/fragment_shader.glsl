#version 330 core

uniform sampler2DArray uTexArray; // Texture-Array an TEXTURE0 binden
uniform bool uUseTexture;         // Host schaltet Texturpfad an/aus
uniform vec4 uBaseColor;          // Grundfarbe (global, pro Draw)

in vec2 vUV;
in vec4 vTint;                    // per-Instance Tint (RGBA)
flat in int vLayer;               // Layer-Index für uTexArray

out vec4 FragColor;

void main()
{
    // Start: Base * Tint (beides kann 1,1,1,1 sein – dann neutral)
    vec4 finalColor = uBaseColor * vTint;

    if (uUseTexture) {
        // WICHTIG: Für Array immer vec3(vUV, vLayer)!
        vec4 texColor = texture(uTexArray, vec3(vUV, vLayer));
        finalColor *= texColor; // Multipliziert Textur ein (Tint wirkt weiter)
    }

    // Optional: frühes Verwerfen
    if (finalColor.a <= 0.0)
    discard;

    FragColor = finalColor;
}
