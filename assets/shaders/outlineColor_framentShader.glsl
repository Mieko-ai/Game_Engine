#version 330 core

uniform sampler2DArray uTexArray; // Texture-Array an TEXTURE0 binden
uniform bool uUseTexture;         // Host schaltet Texturpfad an/aus

in vec2 vUV;
in vec4 vTint;                    // per-Instance Tint (RGBA)
flat in int vLayer;               // Layer-Index für uTexArray

uniform vec3 outlineColorIN;
out vec4 FragColor;

void main()
{vec4 texColor = texture(uTexArray, vec3(vUV, vLayer));
    float alphaCenter = texColor.a;

    // Nachbarn abtasten (kleine Offsets in UV):
    float maxNeighbor = 0.0;
    float offset = 1.5 / 64.0; // kommt auf Auflösung an
    maxNeighbor = max(maxNeighbor, texture(uTexArray, vec3(vUV + vec2( offset,  0.0), vLayer)).a);
    maxNeighbor = max(maxNeighbor, texture(uTexArray, vec3(vUV + vec2(-offset,  0.0), vLayer)).a);
    maxNeighbor = max(maxNeighbor, texture(uTexArray, vec3(vUV + vec2( 0.0,  offset), vLayer)).a);
    maxNeighbor = max(maxNeighbor, texture(uTexArray, vec3(vUV + vec2( 0.0, -offset), vLayer)).a);
    // (kannst auch 8 Richtungen nehmen)

    vec4 outlineColor = vec4(outlineColorIN, 1.0);
    vec4 baseColor    = texColor * vTint;

    // Fallunterscheidung:
    if (alphaCenter > 0.1) {
        // normales Sprite
        FragColor = baseColor;
    } else if (maxNeighbor > 0.1) {
        // Rand-Pixel: außen transparent, aber direkt an einen undurchsichtigen Pixel angrenzend
        FragColor = outlineColor;
    } else {
        discard;
    }

}
