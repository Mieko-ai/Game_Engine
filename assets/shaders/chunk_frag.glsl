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

// Textur→Flat-Überblendung: x = Startdistanz (Blöcke), y = 1/(Ende-Start).
// Der texturierte Nahband-Pfad mischt über dieses Fenster auf EXAKT die Farbe,
// die der Flat-Pfad dahinter zeichnet (dieselbe Palette-Zelle). Das Fenster endet
// VOR der LOD-Bandgrenze, ab der gemeshte Chunks in den Flat-Bucket wandern —
// dort sind beide Darstellungen dann pixelgleich und der Mesh-Wechsel ändert nur
// noch die Geometrie, nicht mehr Farbe und Textur (kein sichtbarer Ring mehr).
// Ungesetzt (vec2(0)) ergibt Gewicht 0 → exakt altes Voll-Textur-Verhalten.
uniform vec2 uTexFade;

flat in int vTexId;
in vec2 vUV;
in vec3 vRelPos;
flat in vec3 vNormal; // Face-Normale — noch ungenutzt, vorgesehen für Licht/Raytracing

// Ein-/Ausblenden per ECHTEM Alpha: 0 = voll sichtbar, 1 = komplett weg.
// 0 ist der Default aller Vertex-Pfade, die nichts setzen — der gemeinsame Frag
// bleibt damit für Fern-Pool und Legacy unverändert. Kommt als flat-Varying,
// weil der Region-Pfad den Wert PRO CHUNK-SLOT braucht: ein skalares Uniform
// hätte den MultiDraw-Batch pro fadendem Chunk zerrissen.
// Fragmente mit vFade > 0 werden in einem eigenen Blending-Sub-Pass gezeichnet
// (Depth-Write aus) — der Batch-Hotpath läuft immer mit vFade == 0.
flat in float vFade;

out vec4 FragColor;

void main() {
    float dist = length(vRelPos);

    if (uRenderMode != 0) {
        // vTexId trägt die 8-bit paletteId (Render-Layer in den High-Bits).
        vec4 pc = texelFetch(uPalette, ivec2(vTexId, 0), 0);
        // Modus 1 (opake Pässe/Fern-Tiles) erzwingt Alpha 1 — nur der
        // Transparent-Pass (Modus 2) nutzt die Palette-Deckkraft.
        FragColor = vec4(pc.rgb, uRenderMode == 2 ? pc.a : 1.0);

    } else {
        // Textur-Pfad: Array-Layer bleibt 6-bit (v1-Limit: 64 texturierte Looks).
        FragColor = texture(uTexArray, vec3(vUV, float(vTexId & 63)));

        if (FragColor.a < 0.1)
        discard;

        // Nach dem discard: Cutout bleibt Cutout, nur die FARBE wandert Richtung
        // Flat-Palette. Das eine texelFetch läuft ausschliesslich im Fade-Fenster.
        float tw = clamp((dist - uTexFade.x) * uTexFade.y, 0.0, 1.0);
        if (tw > 0.0) {
            vec4 pc = texelFetch(uPalette, ivec2(vTexId, 0), 0);
            FragColor.rgb = mix(FragColor.rgb, pc.rgb, tw);
        }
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
    float haze = clamp((dist - uFogHaze.x) * uFogHaze.y, 0.0, 1.0) * uFogHaze.z;
    float fern = clamp((dist - uFogStart) / (uFogEnd - uFogStart), 0.0, 1.0);
    float fog  = 1.0 - (1.0 - haze) * (1.0 - fern);
    FragColor.rgb = mix(FragColor.rgb, uFogColor, fog);

    // Zuletzt: Ein-/Ausblenden. Multiplikativ, damit der Cutout-Alpha des
    // Textur-Pfads erhalten bleibt (Laub blendet als Laub ein, nicht als Quad).
    FragColor.a *= 1.0 - vFade;
}
