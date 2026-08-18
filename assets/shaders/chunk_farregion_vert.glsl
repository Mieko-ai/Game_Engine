#version 330 core

layout(location = 0) in uint inPacked;
layout(location = 1) in vec3 inRegionOrigin; // pro MDI-Command via baseInstance (divisor 1), rebase-relativ

uniform mat4 uViewProj;
uniform vec3 uCamPosRel;       // Kameraposition im rebase-relativen Raum (für Fog)
uniform float uCoordScaleXZ;   // 16.0 — x/z stehen in Zell-Einheiten (buildFarRegion)

flat out int vTexId;
out vec2 vUV;
out vec3 vRelPos;
flat out vec3 vNormal;         // Face-Normale (für Licht/Raytracing im Frag-Shader)

// Face-Konvention des Meshers: PX=0, NX=1, PY=2 (oben), NY=3, PZ=4, NZ=5.
const vec3 kFaceNormal[6] = vec3[6](
    vec3( 1.0, 0.0, 0.0), vec3(-1.0, 0.0, 0.0),
    vec3( 0.0, 1.0, 0.0), vec3( 0.0,-1.0, 0.0),
    vec3( 0.0, 0.0, 1.0), vec3( 0.0, 0.0,-1.0));

void main() {
    float x   = float((inPacked >> 27) & 0x1Fu) * uCoordScaleXZ;
    float y   = float((inPacked >> 18) & 0x1FFu);
    float z   = float((inPacked >> 13) & 0x1Fu) * uCoordScaleXZ;
    int   face  = int((inPacked >> 10) & 0x7u);
    // 10-bit paletteId: texId-Bits (9..4) + Render-Layer (3..0) als Bank-High-Bits.
    vTexId      = int((inPacked >> 4) & 0x3Fu) | (int(inPacked & 0xFu) << 6);

    vec3 wp = inRegionOrigin + vec3(x, y, z);
    gl_Position = uViewProj * vec4(wp, 1.0);
    vRelPos = wp - uCamPosRel;
    vNormal = kFaceNormal[min(face, 5)];

    // Region-Tiles laufen nur im Flat-Pfad (uRenderMode=1) — vUV nur fürs Interface.
    if (face == 2 || face == 3)      vUV = vec2(x, z);
    else if (face == 0 || face == 1) vUV = vec2(z, y);
    else                             vUV = vec2(x, y);
}
