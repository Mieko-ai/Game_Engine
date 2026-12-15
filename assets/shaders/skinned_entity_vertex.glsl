#version 430 core

layout(location = 0) in vec3 inLocalPosition;
layout(location = 1) in vec2 inLocalUV;
layout(location = 2) in vec3 inWorldPosition;
layout(location = 3) in vec3 inScale;
layout(location = 4) in vec4 inRotationQuat;
layout(location = 5) in vec4 inTint;
layout(location = 6) in int inLayer;
layout(location = 7) in int inSlot;
layout(location = 8) in uvec4 inJointIndices;
layout(location = 9) in vec4 inJointWeights;
layout(location = 10) in int inBonePaletteOffset;
layout(location = 11) in int inBonePaletteCount;
layout(location = 12) in vec3 inPrevWorldPosition;
layout(location = 13) in vec4 inPrevRotationQuat;

layout(std430, binding = 0) readonly buffer BonePaletteBuffer {
    mat4 uBoneMatrices[];
};

out vec2 vUV;
out vec4 vTint;
flat out int vLayer;
flat out int vFaceSlot;
out vec3 vRelPos;

uniform mat4 uViewProj;
uniform vec3 uCamPosRel;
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

mat3 quatToMat3(vec4 q) {
    vec4 n = normalize(q);
    float x = n.x, y = n.y, z = n.z, w = n.w;
    float xx = x*x, yy = y*y, zz = z*z;
    float xy = x*y, xz = x*z, yz = y*z;
    float wx = w*x, wy = w*y, wz = w*z;
    // GLSL fuellt mat3(...) SPALTENWEISE. Die Werte stehen deshalb hier
    // spaltenweise — zeilenweise notiert ergab die Transponierte, also die
    // INVERSE Drehung, und jeder Aufrufer musste seinen Yaw negieren.
    return mat3(
        1.0 - 2.0*(yy + zz), 2.0*(xy + wz),       2.0*(xz - wy),       // Spalte 0
        2.0*(xy - wz),       1.0 - 2.0*(xx + zz), 2.0*(yz + wx),       // Spalte 1
        2.0*(xz + wy),       2.0*(yz - wx),       1.0 - 2.0*(xx + yy)  // Spalte 2
    );
}

void main() {
    vec4 localPosition = vec4(inLocalPosition, 1.0);
    float weightSum = dot(inJointWeights, vec4(1.0));
    if (inBonePaletteCount > 0 && weightSum > 0.00001) {
        mat4 skin = mat4(0.0);
        for (int i = 0; i < 4; ++i) {
            float weight = inJointWeights[i];
            uint joint = inJointIndices[i];
            if (weight > 0.0 && joint < uint(inBonePaletteCount))
                skin += uBoneMatrices[inBonePaletteOffset + int(joint)] * weight;
        }
        localPosition = skin * localPosition;
    }

    vec3 scaledLocal = localPosition.xyz * inScale;
    vec3 instanceWorldPos = mix(inWorldPosition, inPrevWorldPosition, uPrevBlend);
    vec4 instanceQuat = blendQuat(inRotationQuat, inPrevRotationQuat, uPrevBlend);
    vec3 rotated = quatToMat3(instanceQuat) * scaledLocal;
    vec3 worldPos = rotated + (instanceWorldPos - uRebaseOrigin);

    gl_Position = uViewProj * vec4(worldPos, 1.0);
    vUV = inLocalUV;
    vTint = inTint;
    vLayer = inLayer;
    vFaceSlot = inSlot;
    vRelPos = worldPos - uCamPosRel;
}
