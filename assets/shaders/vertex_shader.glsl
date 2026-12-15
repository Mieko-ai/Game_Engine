#version 330 core

// --- Mesh-Attribute (pro Vertex, aus deinem statischen Mesh-VBO) ---
layout(location = 0) in vec3 inLocalPosition; // 3D-Vertex-Position im Modellraum
layout(location = 1) in vec2 inLocalUV;       // UV im Mesh

// --- Instanz-Attribute (pro Instanz, aus deinem Instance-VBO) ---
layout(location = 2) in vec3 inWorldPosition; // Welt-Translation
layout(location = 3) in vec3 inScale;         // Nicht-uniforme Skalierung
// Quaternion (x,y,z,w). W = real/skalare Komponente.
layout(location = 4) in vec4 inRotationQuat;
layout(location = 5) in vec4 inTint;          // RGBA (premultiplied empfohlen)
layout(location = 6) in int  inLayer;         // Layer-Index für sampler2DArray (Instanz-Fallback)
layout(location = 7) in int  inSlot;          // Texture-Slot pro Vertex (-1 = Instanz-Layer nutzen)
layout(location = 12) in vec3 inPrevWorldPosition; // Lage im vorigen Update-Tick
layout(location = 13) in vec4 inPrevRotationQuat;

// --- VS->FS ---
out vec2 vUV;
out vec4 vTint;
flat out int vLayer;
flat out int vFaceSlot;
out vec3 vRelPos; // Fragmentposition relativ zur Kamera (Fog-Distanz)

// --- Uniforms ---
uniform mat4 uViewProj;
uniform vec3 uCamPosRel; // Kameraposition im rebase-relativen Raum (für Fog)
// Rebase-Origin (s. RenderRebase.h). inWorldPosition ist ABSOLUT; die Verschiebung
// in den kamera-relativen Raum passiert hier statt vorher auf der CPU.
uniform vec3 uRebaseOrigin;
// Gewicht des VORIGEN Update-Ticks: 0 = aktuelle Lage, 1 = vorige Lage.
// Bewusst so herum, damit eine nicht gesetzte Uniform (Standardwert 0) die
// alte, uninterpolierte Darstellung ergibt und nicht ruckwaerts springt.
uniform float uPrevBlend;

// Kuerzester Bogen zwischen zwei Ticks. Bei 8,3 ms ist der Winkel so klein,
// dass normalisiertes LERP optisch nicht von SLERP zu unterscheiden ist.
vec4 blendQuat(vec4 cur, vec4 prev, float w) {
    if (w <= 0.0 || dot(prev, prev) < 1e-8) return cur; // kein Vorzustand
    vec4 p = (dot(prev, cur) < 0.0) ? -prev : prev;     // q und -q sind gleich
    return normalize(mix(cur, p, w));
}

// Hilfsfunktion: Quaternion -> 3x3 Rotationsmatrix
mat3 quatToMat3(vec4 q) {
    // Normieren (sicher gegen krumme Eingaben)
    vec4 n = normalize(q);
    float x = n.x, y = n.y, z = n.z, w = n.w;

    float xx = x*x, yy = y*y, zz = z*z;
    float xy = x*y, xz = x*z, yz = y*z;
    float wx = w*x, wy = w*y, wz = w*z;

    // GLSL fuellt mat3(...) SPALTENWEISE. Die Werte stehen deshalb hier
    // spaltenweise — zeilenweise notiert ergab die Transponierte, also die
    // INVERSE Drehung, und jeder Aufrufer musste seinen Yaw negieren.
    return mat3(
    1.0 - 2.0*(yy + zz),  2.0*(xy + wz),        2.0*(xz - wy),        // Spalte 0
    2.0*(xy - wz),        1.0 - 2.0*(xx + zz),  2.0*(yz + wx),        // Spalte 1
    2.0*(xz + wy),        2.0*(yz - wx),        1.0 - 2.0*(xx + yy)   // Spalte 2
    );
}

void main()
{
    // Skalieren -> Rotieren -> Translieren
    vec3 scaledLocal = inLocalPosition * inScale;
    vec3 instanceWorldPos = mix(inWorldPosition, inPrevWorldPosition, uPrevBlend);
    vec4 instanceQuat     = blendQuat(inRotationQuat, inPrevRotationQuat, uPrevBlend);
    vec3 rotated     = quatToMat3(instanceQuat) * scaledLocal;
    // Klammern bewusst: (inWorldPosition - uRebaseOrigin) ZUERST, damit die grosse
    // absolute Koordinate sofort klein wird. (rotated + inWorldPosition) - uRebaseOrigin
    // waere numerisch schlechter, weil die Zwischensumme gross bleibt.
    vec3 worldPos    = rotated + (instanceWorldPos - uRebaseOrigin);

    gl_Position = uViewProj * vec4(worldPos, 1.0);

    vUV       = inLocalUV;
    vTint     = inTint;
    vLayer    = inLayer;
    vFaceSlot = inSlot;
    vRelPos   = worldPos - uCamPosRel;
}
