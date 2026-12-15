#version 330 core

layout(location = 0) in uint inPacked;
layout(location = 1) in uint inSlotLod; // Slot Bits 0..5, LOD ab Bit 6
layout(location = 2) in uint inMorphY2; // Viertel-Blöcke; 0xFFFF = kein Ziel
// Kantenmaske fuers Rand-Overlay, 1 Byte pro Vertex (ChunkEdgeMask):
// Bit0 = -U, Bit1 = +U, Bit2 = -V, Bit3 = +V, bezogen auf die vUV-Achsen weiter
// unten. Gesetzt heisst "die Flaeche endet hier" -> der Fragment-Shader darf an
// dieser Zellkante den Rand zeichnen. Ganze 0 = kein Rand (auch der Ruhewert
// eines abgeschalteten Attributs, also der sichere Default).
layout(location = 3) in uint inEdgeMask;

uniform mat4 uViewProj;
uniform vec3 uRegionOrigin;            // rebase-relativer Region-Ursprung (XZ, y = 0)
uniform vec3 uCamPosRel;               // Kameraposition im rebase-relativen Raum (für Fog)
uniform vec2 uTerrainCurveParams;        // Sichtweite in Blöcken, relative Krümmungsstärke
uniform float uCoordScaleXZ;           // 1.0 = Chunk-Slots (Block-Einheiten), 16.0 = Region-Tiles (Zell-Einheiten)
uniform vec2 uFarMorphRangeChunks;      // LOD-6→7-Morphband in Chunk-Distanzen
uniform vec2 uLod4MorphRangeChunks;     // LOD-4→5-Morphband in Chunk-Distanzen
uniform vec2 uLod5MorphRangeChunks;     // LOD-5→6-Morphband in Chunk-Distanzen
// Ein-/Ausblenden per Alpha, PRO Chunk-Slot (0 = voll sichtbar, 1 = komplett
// weg). Als Array, damit ein einblendender Chunk den MultiDraw-Batch seiner
// Region nicht zerreißt — nur der Blending-STATE trennt die Pässe, nicht der
// Draw-Call. uFadeScalar > 0 überschreibt es für Einzel-Slot-Draws.
uniform float uSlotFade[64];
uniform float uFadeScalar;

flat out int vTexId;
out vec2 vUV;
out vec3 vRelPos;
flat out vec3 vNormal;     // Face-Normale (für Licht/Raytracing im Frag-Shader)
flat out float vFade;
flat out int vLod;
flat out int vAdaptiveSurface;
flat out int vEdgeMask;

// Face-Konvention: PX=0, NX=1, PY=2, NY=3, PZ=4, NZ=5, adaptive PY=6.
const vec3 kFaceNormal[6] = vec3[6](
    vec3( 1.0, 0.0, 0.0), vec3(-1.0, 0.0, 0.0),
    vec3( 0.0, 1.0, 0.0), vec3( 0.0,-1.0, 0.0),
    vec3( 0.0, 0.0, 1.0), vec3( 0.0, 0.0,-1.0));

void main() {
    // Coordinates are packed in half-block units. Region tiles scale their X/Z cells
    // only after this conversion back to block units.
    float x   = float((inPacked >> 26) & 0x3Fu) * 0.5 * uCoordScaleXZ;
    float y   = float((inPacked >> 17) & 0x1FFu) * 0.5;
    float z   = float((inPacked >> 11) & 0x3Fu) * 0.5 * uCoordScaleXZ;
    int   face  = int((inPacked >> 8) & 0x7u);
    vAdaptiveSurface = face == 6 ? 1 : 0;
    // 8-bit paletteId: texId-Bits (7..2) + Render-Layer (1..0).
    vTexId      = int((inPacked >> 2) & 0x3Fu) | (int(inPacked & 0x3u) << 6);

    vEdgeMask = int(inEdgeMask & 0xFu);

    uint slot = inSlotLod & 63u;
    vFade = uFadeScalar > 0.0 ? uFadeScalar : uSlotFade[int(slot)];
    vLod = int(inSlotLod >> 6u);

    // Chunk-Offset arithmetisch aus dem Slot — kein Uniform-Array nötig.
    vec3 chunkOff = vec3(float(slot & 7u), 0.0, float(slot >> 3u)) * 16.0;
    vec3 wp = uRegionOrigin + chunkOff + vec3(x, y, z);
    if ((vLod == 3 || vLod == 4 || vLod == 5 || vLod == 6) &&
        inMorphY2 != 0xFFFFu) {
        float dChunks = max(abs(wp.x - uCamPosRel.x), abs(wp.z - uCamPosRel.z)) / 16.0;
        float morph;
        if (vLod == 3 || vLod == 4) {
            morph = smoothstep(uLod4MorphRangeChunks.x, uLod4MorphRangeChunks.y, dChunks);
        } else if (vLod == 5) {
            morph = smoothstep(uLod5MorphRangeChunks.x, uLod5MorphRangeChunks.y, dChunks);
        } else {
            morph = smoothstep(uFarMorphRangeChunks.x, uFarMorphRangeChunks.y, dChunks);
            float edge = min(min(x, 16.0 - x), min(z, 16.0 - z));
            if (edge < 0.01 && dChunks >= uFarMorphRangeChunks.y - 2.0) morph = 1.0;
        }
        wp.y = mix(y, float(inMorphY2) * 0.25, morph);
    }
    vec2 fromCamera = wp.xz - uCamPosRel.xz;
    wp.y -= uTerrainCurveParams.y * dot(fromCamera, fromCamera) /
            max(uTerrainCurveParams.x, 1.0);
    gl_Position = uViewProj * vec4(wp, 1.0);
    vRelPos = wp - uCamPosRel;
    vNormal = face == 6 ? kFaceNormal[2] : kFaceNormal[min(face, 5)]; // 6 = adaptive +Y-Facette

    // Local chunk coords; tiling via the sampler's GL_REPEAT wrap (keeps mip derivatives smooth)
    if (face == 2 || face == 3 || face == 6) vUV = vec2(x, z); // +Y/-Y/adaptive +Y
    else if (face == 0 || face == 1) vUV = vec2(z, y); // +X/-X
    else                             vUV = vec2(x, y); // +Z/-Z
}
