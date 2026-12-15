#version 330 core

uniform sampler2DArray uTexArray;
uniform int uRenderMode;       // 0 = textured, 1 = flat + textured Far-Terrain, 2 = flat mit Alpha
uniform sampler2D uPalette;     // 1024×1 RGBA: Flat-Farbe+Alpha, Index = (layer<<6)|texId
uniform bool uAdaptiveTerrainTexture;

// ── Rand-Overlay (block.json "overlay") ───────────────────────────────────
// uOverlayLut: 1024×1 RGBA wie uPalette, gleicher Index (layer<<6)|texId.
// R = Array-Layer der Overlay-Textur (als Byte, also NICHT auf die 6 texId-Bits
// begrenzt), A > 0 = dieser Look hat ueberhaupt ein Overlay. Der Umweg ueber eine
// LUT ist noetig, weil im 32-bit-Chunk-Vertex kein Bit mehr frei ist.
// Die Textur selbst ist ein 4x4-Kachelblatt (16 Kantenkombinationen), siehe unten.
uniform sampler2D uOverlayLut;
// Eigenes Array fuer die Overlays, getrennt von uTexArray: so darf das
// Kachelblatt eine andere Aufloesung als die Blocktexturen haben.
uniform sampler2DArray uOverlayArray;
uniform bool uBlockOverlay;     // globaler Schalter (ImGui/game.json)

uniform vec3 uFogColor;
uniform float uFogStart;
uniform float uFogEnd;
// Haze-Vorstufe: x = Start, y = 1/(End-Start), z = Sättigung (0 = aus).
// Ungesetzt (vec3(0)) ergibt haze = 0 → exakt altes Ein-Rampen-Verhalten.
uniform vec3 uFogHaze;
uniform bool uShowLodColors;

// Textur→Flat-Überblendung: x = Startdistanz (Blöcke), y = 1/(Ende-Start).
// Der texturierte Nahband-Pfad mischt über dieses Fenster auf EXAKT den Farbpfad,
// den der Flat-Pfad dahinter zeichnet (Textur + gleiche Palettentönung). Das Fenster endet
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
flat in int vLod;
flat in int vAdaptiveSurface;
// Pro Quad: an welchen der vier In-Plane-Kanten endet die Flaeche?
// Bit0 = -U, Bit1 = +U, Bit2 = -V, Bit3 = +V. 0 = nirgends -> kein Rand.
// Der Wert ist gleichzeitig der Kachelindex im 4x4-Blatt der Overlay-Textur.
flat in int vEdgeMask;

out vec4 FragColor;

vec3 lodDebugColor(int lod) {
    if (lod <= 0) return vec3(0.10, 1.00, 0.08); // gruen
    if (lod == 1) return vec3(0.00, 0.80, 1.00); // cyan
    if (lod == 2) return vec3(0.08, 0.25, 1.00); // blau
    if (lod == 3) return vec3(0.65, 0.08, 1.00); // violett
    if (lod == 4) return vec3(1.00, 0.05, 0.80); // magenta
    if (lod == 5) return vec3(1.00, 0.82, 0.00); // gelb
    if (lod == 6) return vec3(1.00, 0.04, 0.02); // rot
    return vec3(1.00, 0.18, 0.48);               // pink (LOD 7+)
}

void main() {
    float dist = length(vRelPos);

    if (uRenderMode != 0) {
        if (vNormal == vec3(0, 1, 0) && uAdaptiveTerrainTexture) {
            // Flat/far terrain keeps world-aligned top textures across LODs while
            // side walls retain the inexpensive palette path. UVs are in block
            // units in every chunk/region vertex shader, so tile borders repeat
            // on the same texel boundary.
            FragColor = texture(uTexArray, vec3(vUV, float(vTexId & 63)));
            if (FragColor.a < 0.1) discard;
            vec4 pc = texelFetch(uPalette, ivec2(vTexId, 0), 0);
            FragColor.rgb = mix(FragColor.rgb, pc.rgb, 0.25);
            FragColor.a = uRenderMode == 2 ? FragColor.a * pc.a : 1.0;
        } else {
            // vTexId carries the 8-bit paletteId (render layer in the high bits).
            vec4 pc = texelFetch(uPalette, ivec2(vTexId, 0), 0);
            // Mode 1 forces opaque alpha; only the transparent pass uses palette alpha.
            FragColor = vec4(pc.rgb, uRenderMode == 2 ? pc.a : 1.0);
        }

    } else {
        // Textur-Pfad: Array-Layer bleibt 6-bit (v1-Limit: 64 texturierte Looks).
        FragColor = texture(uTexArray, vec3(vUV, float(vTexId & 63)));

        if (FragColor.a < 0.1)
        discard;

        // Nach dem discard: Cutout bleibt Cutout. Das Fade-Ziel muss exakt dem
        // Flat-/Fernpfad entsprechen: Oberseiten behalten dieselbe 25%-Tönung,
        // sonst entsteht am LOD-Ring ein heller/dunkler Farbsprung.
        float tw = clamp((dist - uTexFade.x) * uTexFade.y, 0.0, 1.0);
        if (tw > 0.0) {
            vec4 pc = texelFetch(uPalette, ivec2(vTexId, 0), 0);
            vec3 fadeTarget = pc.rgb;
            if (uAdaptiveTerrainTexture && vNormal == vec3(0, 1, 0))
                fadeTarget = mix(FragColor.rgb, pc.rgb, 0.25);
            FragColor.rgb = mix(FragColor.rgb, fadeTarget, tw);
        }

        // ── Rand-Overlay: HIER faellt die Entscheidung, ob ein Rand gezeichnet
        // wird. Der Mesher liefert nur, AN WELCHEN Kanten die Flaeche endet;
        // welche Pixel zu welcher Kante gehoeren, ergibt sich aus der Position
        // in der Blockzelle. Nach dem discard (Cutout bleibt Cutout) und vor
        // brightness/Fog, damit der Rand wie die Basistextur beleuchtet und
        // benebelt wird.
        if (uBlockOverlay && vEdgeMask != 0) {
            vec4 lut = texelFetch(uOverlayLut, ivec2(vTexId, 0), 0);
            if (lut.a > 0.5) {
                // vUV laeuft in BLOCK-Einheiten (Tiling ueber GL_REPEAT), also
                // liefert fract() die blocklokale 0..1-Koordinate - auch mitten
                // in einem greedy-gemergten Quad, das viele Bloecke ueberspannt.
                // Die Overlay-Textur ist ein 4x4-KACHELBLATT mit einer Kachel
                // pro Kantenkombination, Index == Kantenmaske: Spalte = U-Bits,
                // Zeile = V-Bits. Damit steckt die gesamte Eckbehandlung in der
                // Textur. Laeuft die Flaeche an einer Kante weiter, zieht der
                // Streifen der anderen Kante bis ganz in die Ecke und stoesst
                // dort nahtlos an den Streifen des Nachbarblocks. Die alte
                // Ein-Kachel-Variante schnitt die Ecke immer auf Gehrung und
                // liess an jedem Nachbarn eine keilfoermige Luecke stehen.
                vec2 tile = vec2(float(vEdgeMask & 3), float((vEdgeMask >> 2) & 3));
                vec2 uv   = (tile + fract(vUV)) * 0.25;
                // Ableitungen explizit aus dem STETIGEN vUV, nur mit der
                // Kachelgroesse skaliert. Mit den impliziten Ableitungen von uv
                // wuerde der fract()-Sprung an jeder Zellgrenze die Mip-Auswahl
                // sprengen -> eine verwaschene Linie auf jeder Blockkante.
                // Breite, Farbe und Eckenschnitt stehen komplett in der Textur.
                vec4 ov = textureGrad(uOverlayArray,
                                      vec3(uv, floor(lut.r * 255.0 + 0.5)),
                                      dFdx(vUV) * 0.25, dFdy(vUV) * 0.25);
                // Mit derselben Rampe ausblenden wie die Basistextur, sonst
                // bliebe am LOD-3->4-Ring eine Kontur ohne Textur stehen.
                FragColor.rgb = mix(FragColor.rgb, ov.rgb, ov.a * (1.0 - tw));
            }
        }
    }
    float brightness = 1.0;

    if (vAdaptiveSurface != 0) {
        // Adaptive terrain has no voxel side quads. Approximate their darkened
        // contribution from the triangle slope, so a distant slope keeps the
        // same average brightness as the near voxel staircase (tops=1, sides=.8).
        vec3 geometricNormal = cross(dFdx(vRelPos), dFdy(vRelPos));
        if (geometricNormal.y < 0.0) geometricNormal = -geometricNormal;
        if (dot(geometricNormal, geometricNormal) > 1e-8) {
            vec3 n = normalize(geometricNormal);
            float slope = (abs(n.x) + abs(n.z)) / max(n.y, 1e-4);
            float darkSideFraction = clamp(slope / (1.0 + slope), 0.0, 1.0);
            brightness = mix(1.0, 0.8, darkSideFraction);
        }
    } else if (vNormal == vec3(0, 1, 0)) {       // oben
        brightness = 1.0;
    } else if (vNormal == vec3(0, -1, 0)) {     // unten
        brightness = 0.5;
    } else {                                     // Seiten
        brightness = 0.8;
    }
    FragColor.rgb *= brightness;


    // Distanz-Fog Richtung Skybox-Horizont (nach der Farbwahl, discard bleibt davor).
    // Zweistufig: Haze-Schleier (sättigt bei uFogHaze.z) über dem groben LOD +
    // Horizont-Rampe (erreicht 1). Multiplikativ kombiniert wie zwei Medien.
    float haze = clamp((dist - uFogHaze.x) * uFogHaze.y, 0.0, 1.0) * uFogHaze.z;
    float fern = clamp((dist - uFogStart) / (uFogEnd - uFogStart), 0.0, 1.0);
    float fog  = 1.0 - (1.0 - haze) * (1.0 - fern);
    FragColor.rgb = mix(FragColor.rgb, uFogColor, fog);

    // Nach dem Nebel anwenden, damit die LOD-Grenzen auch in der Ferne sichtbar
    // bleiben. Der Schalter wird nur im Entwicklungs-Build angeboten.
    if (uShowLodColors)
        FragColor.rgb = mix(FragColor.rgb, lodDebugColor(vLod), 0.90);

    // Zuletzt: Ein-/Ausblenden. Multiplikativ, damit der Cutout-Alpha des
    // Textur-Pfads erhalten bleibt (Laub blendet als Laub ein, nicht als Quad).
    FragColor.a *= 1.0 - vFade;
}
