#version 330 core

uniform sampler2DArray uTexArray;
uniform int uRenderMode;       // 0 = textured, 1 = flat opak, 2 = flat mit Alpha (Pass T)
uniform sampler2D uPalette;     // 1024×1 RGBA: Flat-Farbe+Alpha, Index = (layer<<6)|texId

uniform vec3 uFogColor;
uniform float uFogStart;
uniform float uFogEnd;
// Haze-Vorstufe: x = Start, y = 1/(End-Start), z = Sättigung (0 = aus).
// Ungesetzt (vec3(0)) ergibt haze = 0 → exakt altes Ein-Rampen-Verhalten.
uniform vec3 uFogHaze;

// LOD-Cross-Fade (Screen-Door). 0 = kein Fade (Default aller Programme — der
// gemeinsame Frag bleibt damit für Fern-Pool/Transparent/Legacy bit-identisch).
// >0 = Fade-IN (neuer LOD, sichtbarer Anteil = uLodFade).
// <0 = Fade-OUT (alter LOD, sichtbarer Anteil = -uLodFade); komplementäres
// Dither zum Fade-IN → lückenlose Kreuz-Auflösung beim LOD-Wechsel.
uniform float uLodFade;

flat in int vTexId;
in vec2 vUV;
in vec3 vRelPos;
flat in vec3 vNormal; // Face-Normale — noch ungenutzt, vorgesehen für Licht/Raytracing

out vec4 FragColor;

// 4×4-Bayer-Schwelle in [0,1) aus der Bildschirmposition (stabiles Screen-Door-Muster).
float bayer4x4(vec2 fc) {
    const float m[16] = float[16](
         0.0/16.0,  8.0/16.0,  2.0/16.0, 10.0/16.0,
        12.0/16.0,  4.0/16.0, 14.0/16.0,  6.0/16.0,
         3.0/16.0, 11.0/16.0,  1.0/16.0,  9.0/16.0,
        15.0/16.0,  7.0/16.0, 13.0/16.0,  5.0/16.0);
    int ix = int(mod(fc.x, 4.0));
    int iy = int(mod(fc.y, 4.0));
    return m[iy * 4 + ix];
}

void main() {
    // LOD-Cross-Fade zuerst — spart die Farbberechnung für verworfene Fragmente.
    if (uLodFade != 0.0) {
        float d = bayer4x4(gl_FragCoord.xy);
        if (uLodFade > 0.0) { if (d >= uLodFade)       discard; } // Fade-IN (neuer LOD)
        else                { if (d <  1.0 + uLodFade) discard; } // Fade-OUT (alter LOD)
    }

    if (uRenderMode != 0) {
        // vTexId trägt die 10-bit paletteId (Render-Layer in den High-Bits).
        vec4 pc = texelFetch(uPalette, ivec2(vTexId, 0), 0);
        // Modus 1 (opake Pässe/Fern-Tiles) erzwingt Alpha 1 — nur der
        // Transparent-Pass (Modus 2) nutzt die Palette-Deckkraft.
        FragColor = vec4(pc.rgb, uRenderMode == 2 ? pc.a : 1.0);

    } else {
        // Textur-Pfad: Array-Layer bleibt 6-bit (v1-Limit: 64 texturierte Looks).
        FragColor = texture(uTexArray, vec3(vUV, float(vTexId & 63)));

        if (FragColor.a < 0.1)
        discard;



    }
    float brightness = 1.0;

    if (vNormal == vec3(0, 1, 0))       // oben
    brightness = 1.0;
    else if (vNormal == vec3(0, -1, 0)) // unten
    brightness = 0.5;
    else // Seiten
    brightness = 0.8;
    FragColor.rgb *= brightness;


    // Distanz-Fog Richtung Skybox-Horizont (nach der Farbwahl, discard bleibt davor).
    // Zweistufig: Haze-Schleier (sättigt bei uFogHaze.z) über dem groben LOD +
    // Horizont-Rampe (erreicht 1). Multiplikativ kombiniert wie zwei Medien.
    float dist = length(vRelPos);
    float haze = clamp((dist - uFogHaze.x) * uFogHaze.y, 0.0, 1.0) * uFogHaze.z;
    float fern = clamp((dist - uFogStart) / (uFogEnd - uFogStart), 0.0, 1.0);
    float fog  = 1.0 - (1.0 - haze) * (1.0 - fern);
    FragColor.rgb = mix(FragColor.rgb, uFogColor, fog);
}
