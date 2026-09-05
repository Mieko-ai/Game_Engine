#version 330 core

layout(location = 0) in uint inPacked;

uniform mat4 uViewProj;
uniform vec3 uChunkOrigin;
uniform vec3 uCamPosRel;   // Kameraposition im rebase-relativen Raum (für Fog)
// Ein-/Ausblenden per Alpha (0 = voll sichtbar, 1 = komplett weg). Pro Draw —
// der Legacy-Pfad zeichnet ohnehin einen Chunk pro Call.
uniform float uFadeScalar;

flat out int vTexId;
out vec2 vUV;
out vec3 vRelPos;          // Fragmentposition relativ zur Kamera (Fog-Distanz)
flat out vec3 vNormal;     // Face-Normale (für Licht/Raytracing im Frag-Shader)
flat out float vFade;

// Face-Konvention des Meshers: PX=0, NX=1, PY=2 (oben), NY=3, PZ=4, NZ=5.
const vec3 kFaceNormal[6] = vec3[6](
    vec3( 1.0, 0.0, 0.0), vec3(-1.0, 0.0, 0.0),
    vec3( 0.0, 1.0, 0.0), vec3( 0.0,-1.0, 0.0),
    vec3( 0.0, 0.0, 1.0), vec3( 0.0, 0.0,-1.0));

void main() {
    // Coordinates are packed in half-block units so blockVolume can emit 1/2³ voxels.
    float x   = float((inPacked >> 26) & 0x3Fu) * 0.5;
    float y   = float((inPacked >> 17) & 0x1FFu) * 0.5;
    float z   = float((inPacked >> 11) & 0x3Fu) * 0.5;
    int   face  = int((inPacked >> 8) & 0x7u);
    // 8-bit paletteId: texId-Bits (7..2) + Render-Layer (1..0).
    vTexId      = int((inPacked >> 2) & 0x3Fu) | (int(inPacked & 0x3u) << 6);

    vFade = uFadeScalar;

    vec3 wp = uChunkOrigin + vec3(x, y, z);
    gl_Position = uViewProj * vec4(wp, 1.0);
    vRelPos = wp - uCamPosRel;
    vNormal = kFaceNormal[min(face, 5)]; // min: Points-LOD kann Garbage-Face tragen

    // Local chunk coords; tiling via the sampler's GL_REPEAT wrap (keeps mip derivatives smooth)
    if (face == 2 || face == 3)      vUV = vec2(x, z); // +Y/-Y
    else if (face == 0 || face == 1) vUV = vec2(z, y); // +X/-X
    else                             vUV = vec2(x, y); // +Z/-Z
}
