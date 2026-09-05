#version 330 core

layout(location = 0) in uint inPacked;
layout(location = 1) in uint inSlot;   // Chunk-Slot 0..63 innerhalb der Region (z*8 + x)

uniform mat4 uViewProj;
uniform vec3 uRegionOrigin;            // rebase-relativer Region-Ursprung (XZ, y = 0)
uniform vec3 uCamPosRel;               // Kameraposition im rebase-relativen Raum (für Fog)
uniform float uCoordScaleXZ;           // 1.0 = Chunk-Slots (Block-Einheiten), 16.0 = Region-Tiles (Zell-Einheiten)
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

// Face-Konvention des Meshers: PX=0, NX=1, PY=2 (oben), NY=3, PZ=4, NZ=5.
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
    // 8-bit paletteId: texId-Bits (7..2) + Render-Layer (1..0).
    vTexId      = int((inPacked >> 2) & 0x3Fu) | (int(inPacked & 0x3u) << 6);

    vFade = uFadeScalar > 0.0 ? uFadeScalar : uSlotFade[int(inSlot & 63u)];

    // Chunk-Offset arithmetisch aus dem Slot — kein Uniform-Array nötig.
    vec3 chunkOff = vec3(float(inSlot & 7u), 0.0, float(inSlot >> 3u)) * 16.0;
    vec3 wp = uRegionOrigin + chunkOff + vec3(x, y, z);
    gl_Position = uViewProj * vec4(wp, 1.0);
    vRelPos = wp - uCamPosRel;
    vNormal = kFaceNormal[min(face, 5)]; // min: Points-LOD kann Garbage-Face tragen

    // Local chunk coords; tiling via the sampler's GL_REPEAT wrap (keeps mip derivatives smooth)
    if (face == 2 || face == 3)      vUV = vec2(x, z); // +Y/-Y
    else if (face == 0 || face == 1) vUV = vec2(z, y); // +X/-X
    else                             vUV = vec2(x, y); // +Z/-Z
}
