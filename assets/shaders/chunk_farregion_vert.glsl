#version 330 core

layout(location = 0) in uint inPacked;
layout(location = 1) in vec3 inRegionOrigin; // pro MDI-Command via baseInstance (divisor 1), rebase-relativ

uniform mat4 uViewProj;
uniform vec3 uCamPosRel;       // Kameraposition im rebase-relativen Raum (für Fog)
uniform vec2 uTerrainCurveParams; // Sichtweite in Blöcken, relative Krümmungsstärke
uniform float uCoordScaleXZ;   // 8.0 — packed x/z steps represent 4 world blocks

flat out int vTexId;
out vec2 vUV;
out vec3 vRelPos;
flat out vec3 vNormal;         // Face-Normale (für Licht/Raytracing im Frag-Shader)
// Fern-Region-Tiles blenden nicht ein: sie liegen jenseits des Chunk-Tile-Rings
// tief im Fog, dort ist das Auftauchen ohnehin nicht sichtbar.
flat out float vFade;
flat out int vLod;
flat out int vAdaptiveSurface;
// Fernband zeichnet Flat-Farben, also nie einen Rand. Das Varying existiert nur,
// weil chunk_frag.glsl dasselbe Interface fuer alle drei Chunk-Pfade hat - ein
// ungeschriebenes in/out liefert im Fragment-Shader undefinierte Werte.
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

    vFade = 0.0;
    vLod = 7;
    vEdgeMask = 0;

    vec3 wp = inRegionOrigin + vec3(x, y, z);
    vec2 fromCamera = wp.xz - uCamPosRel.xz;
    wp.y -= uTerrainCurveParams.y * dot(fromCamera, fromCamera) /
            max(uTerrainCurveParams.x, 1.0);
    gl_Position = uViewProj * vec4(wp, 1.0);
    vRelPos = wp - uCamPosRel;
    vNormal = face == 6 ? kFaceNormal[2] : kFaceNormal[min(face, 5)];

    // Region-Tiles laufen nur im Flat-Pfad (uRenderMode=1) — vUV nur fürs Interface.
    if (face == 2 || face == 3 || face == 6) vUV = vec2(x, z);
    else if (face == 0 || face == 1) vUV = vec2(z, y);
    else                             vUV = vec2(x, y);
}
