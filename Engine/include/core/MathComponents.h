
#pragma once
#include "glm/vec3.hpp"
#include <algorithm>
#include <cmath>

#include "glm/geometric.hpp"

// https://easings.net/

// 1. LERP - Lineare Interpolation
// Bewegt sich mit konstanter Geschwindigkeit von a nach b
// t sollte zwischen 0 und 1 liegen, aber kann mit delta * speed verwendet werden
inline glm::vec3 lerp(glm::vec3 a, glm::vec3 b, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return a + (b - a) * t;
}

inline glm::vec2 lerp(glm::vec2 a, glm::vec2 b, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return a + (b - a) * t;
}

inline glm::vec2 exponentialDecay(glm::vec2 current, glm::vec2 target, float speed, float delta) {
    float t = 1.0f - std::exp(-speed * delta);
    return current + (target - current) * t;
}

inline glm::vec2 smoothstep(glm::vec2 a, glm::vec2 b, float t, float delta) {
    t = std::clamp(t * delta, 0.0f, 1.0f);
    float smoothT = t * t * (3.0f - 2.0f * t);
    return a + (b - a) * smoothT;
}

// 2. SLERP - Sphärische lineare Interpolation
// Ideal für Richtungsvektoren und sanfte Bogenbewegungen
inline glm::vec3 slerp(glm::vec3 a, glm::vec3 b, float t, float delta) {
    t = std::clamp(t * delta, 0.0f, 1.0f);

    // Normalisiere die Vektoren
    glm::vec3 start = glm::normalize(a);
    glm::vec3 end = glm::normalize(b);

    float dot = glm::dot(start, end);
    dot = std::clamp(dot, -1.0f, 1.0f);

    float theta = std::acos(dot) * t;
    glm::vec3 relativeVec = glm::normalize(end - start * dot);

    return start * std::cos(theta) + relativeVec * std::sin(theta);
}

// 3. SMOOTHSTEP - Hermite Interpolation
// Sanfter Start und sanftes Ende (S-Kurve)
inline glm::vec3 smoothstep(glm::vec3 a, glm::vec3 b, float t, float delta) {
    t = std::clamp(t * delta, 0.0f, 1.0f);
    // Smoothstep-Formel: 3t² - 2t³
    float smoothT = t * t * (3.0f - 2.0f * t);
    return a + (b - a) * smoothT;
}

// 4. SMOOTHERSTEP - Verbesserte Version von Smoothstep
// Noch sanftere Übergänge (6t⁵ - 15t⁴ + 10t³)
inline glm::vec3 smootherstep(glm::vec3 a, glm::vec3 b, float t, float delta) {
    t = std::clamp(t * delta, 0.0f, 1.0f);
    float smoothT = t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
    return a + (b - a) * smoothT;
}

// 5. EXPONENTIAL DECAY - Exponentieller Zerfall
// Schnell am Anfang, wird langsamer je näher am Ziel
// speed: höhere Werte = schnellere Annäherung (typisch 5-25)
inline glm::vec3 exponentialDecay(glm::vec3 current, glm::vec3 target, float speed, float delta) {
    float t = 1.0f - std::exp(-speed * delta);
    return current + (target - current) * t;
}

// 6. SPRING DAMPING - Federdämpfung
// Simuliert eine Feder mit Dämpfung (kann überschwingen)
// velocity: Geschwindigkeitsvektor (wird modifiziert, sollte persistent sein)
// stiffness: Federsteifigkeit (typisch 50-300)
// damping: Dämpfung (typisch 5-30, höher = weniger Überschwingen)
inline glm::vec3 springDamping(glm::vec3 current, glm::vec3 target, glm::vec3& velocity,
                        float stiffness, float damping, float delta) {
    glm::vec3 displacement = target - current;
    glm::vec3 springForce = displacement * stiffness;
    glm::vec3 dampingForce = velocity * damping;
    glm::vec3 acceleration = springForce - dampingForce;

    velocity += acceleration * delta;
    return current + velocity * delta;
}

// 7. EASE IN QUAD - Quadratische Beschleunigung
// Startet langsam, wird schneller
inline glm::vec3 easeInQuad(glm::vec3 a, glm::vec3 b, float t, float delta) {
    t = std::clamp(t * delta, 0.0f, 1.0f);
    float easeT = t * t;
    return a + (b - a) * easeT;
}

// 8. EASE OUT QUAD - Quadratische Verzögerung
// Startet schnell, wird langsamer
inline glm::vec3 easeOutQuad(glm::vec3 a, glm::vec3 b, float t, float delta) {
    t = std::clamp(t * delta, 0.0f, 1.0f);
    float easeT = t * (2.0f - t);
    return a + (b - a) * easeT;
}

// 9. EASE IN OUT QUAD - Kombination aus beiden
// Langsam-Schnell-Langsam
inline glm::vec3 easeInOutQuad(glm::vec3 a, glm::vec3 b, float t, float delta) {
    t = std::clamp(t * delta, 0.0f, 1.0f);
    float easeT = t < 0.5f ? 2.0f * t * t : -1.0f + (4.0f - 2.0f * t) * t;
    return a + (b - a) * easeT;
}

// 10. CUBIC BEZIER - Kubische Bézier-Kurve
// Verwendet zwei Kontrollpunkte für komplexe Bewegungen
inline glm::vec3 cubicBezierDelta(glm::vec3 a, glm::vec3 b, glm::vec3 control1, glm::vec3 control2,
                      float t, float delta) {
    t = std::clamp(t * delta, 0.0f, 1.0f);
    float u = 1.0f - t;
    float tt = t * t;
    float uu = u * u;
    float uuu = uu * u;
    float ttt = tt * t;

    return uuu * a + 3.0f * uu * t * control1 + 3.0f * u * tt * control2 + ttt * b;
}

inline glm::vec3 cubicBezier(
    const glm::vec3& p0,
    const glm::vec3& p1,
    const glm::vec3& p2,
    const glm::vec3& p3,
    float t
) {
    float u = 1.0f - t;
    float tt = t * t;
    float uu = u * u;

    glm::vec3 result;
    result.x =
        uu * u * p0.x +
        3 * uu * t * p1.x +
        3 * u * tt * p2.x +
        tt * t * p3.x;

    result.y =
        uu * u * p0.y +
        3 * uu * t * p1.y +
        3 * u * tt * p2.y +
        tt * t * p3.y;

    return result;
}

// 11. MOVE TOWARDS - Bewegt sich mit konstanter Geschwindigkeit
// maxDistanceDelta: maximale Distanz pro Sekunde
inline glm::vec3 moveTowards(glm::vec3 current, glm::vec3 target, float maxDistanceDelta, float delta) {
    glm::vec3 direction = target - current;
    float distance = glm::length(direction);

    if (distance <= maxDistanceDelta * delta || distance == 0.0f) {
        return target;
    }

    return current + direction / distance * maxDistanceDelta * delta;
}

inline glm::vec3 vectorFromPointToPlane(
    const glm::vec3& point,
    const glm::vec3& planePoint,
    const glm::vec3& planeNormal
) {
    glm::vec3 vectorPointToPlanePoint = point - planePoint;
    glm::vec3 normalizedPlaneNormal = glm::normalize(planeNormal);

    float signedDistance =
        glm::dot(vectorPointToPlanePoint, normalizedPlaneNormal);

    // Kürzester Vektor vom Punkt zur Ebene
    return -signedDistance * normalizedPlaneNormal;
}


inline glm::vec3 rotatePointAroundCenter(
    const glm::vec3& center,        // Drehzentrum
    const glm::vec3& point,         // Punkt der rotiert wird
    const glm::vec3& rotationAxis,  // Achse (z.B. (0,1,0) für Y)
    float angleRadians              // Winkel in Radiant!
) {
    // 1. Relativer Vektor vom Zentrum zum Punkt
    glm::vec3 relativePosition = point - center;

    // 2. Quaternion für Rotation erzeugen
    glm::quat rotationQuaternion = glm::angleAxis(angleRadians, glm::normalize(rotationAxis));

    // 3. Rotieren
    glm::vec3 rotatedPosition = rotationQuaternion * relativePosition;

    // 4. Zurück in Weltkoordinaten
    return center + rotatedPosition;
}