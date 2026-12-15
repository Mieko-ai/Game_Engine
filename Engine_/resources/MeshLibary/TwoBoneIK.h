#pragma once

#include <algorithm>
#include <cmath>

#include <glm/glm.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/quaternion.hpp>

// Analytische Zwei-Gelenk-IK (Kosinussatz) plus die Quaternion-Hilfen dafuer.
// Reine Mathematik, kein Engine-Zustand — damit testbar und von Bein, Arm oder
// Greifhaken gleichermassen nutzbar.
namespace ik {

// Rotation aus einer Transformationsmatrix, Skalierung herausgerechnet.
inline glm::quat rotationOf(const glm::mat4& matrix) {
    glm::mat3 basis(matrix);
    for (int column = 0; column < 3; ++column) {
        const float length = glm::length(basis[column]);
        basis[column] = length > 1e-6f
            ? basis[column] / length
            : glm::vec3(column == 0 ? 1.0f : 0.0f,
                        column == 1 ? 1.0f : 0.0f,
                        column == 2 ? 1.0f : 0.0f);
    }
    return glm::normalize(glm::quat_cast(basis));
}

// Kuerzeste Drehung, die `from` auf `to` legt. Beide normalisiert erwartet.
inline glm::quat rotationBetween(const glm::vec3& from, const glm::vec3& to) {
    const float d = glm::clamp(glm::dot(from, to), -1.0f, 1.0f);
    if (d > 0.999999f) return glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    if (d < -0.999999f) {
        // Genau entgegengesetzt: jede senkrechte Achse ist richtig.
        glm::vec3 axis = glm::cross(from, glm::vec3(1.0f, 0.0f, 0.0f));
        if (glm::dot(axis, axis) < 1e-8f)
            axis = glm::cross(from, glm::vec3(0.0f, 1.0f, 0.0f));
        return glm::angleAxis(glm::pi<float>(), glm::normalize(axis));
    }
    return glm::angleAxis(std::acos(d), glm::normalize(glm::cross(from, to)));
}

// Winkelbegrenzte Variante: dreht hoechstens maxRad weit.
inline glm::quat rotationBetweenLimited(const glm::vec3& from, const glm::vec3& to,
                                        float maxRad) {
    const float d = glm::clamp(glm::dot(from, to), -1.0f, 1.0f);
    const float angle = std::acos(d);
    if (angle <= 1e-5f) return glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    if (angle <= maxRad) return rotationBetween(from, to);
    glm::vec3 axis = glm::cross(from, to);
    if (glm::dot(axis, axis) < 1e-10f) return glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    return glm::angleAxis(maxRad, glm::normalize(axis));
}

struct TwoBoneResult {
    glm::quat rootDelta{1.0f, 0.0f, 0.0f, 0.0f}; // Drehung um das Wurzelgelenk
    glm::quat midDelta{1.0f, 0.0f, 0.0f, 0.0f};  // Drehung um das Mittelgelenk
    bool valid = false;
};

// Loest die Kette Wurzel (Huefte) -> Mitte (Knie) -> Spitze (Fuss) so auf, dass
// die Spitze auf `target` landet. Alle Punkte im SELBEN Raum (hier: Modellraum
// des Rigs). Rueckgabe sind Delta-Drehungen, die auf die bestehenden globalen
// Gelenkrotationen multipliziert werden.
//
// maxBendRad begrenzt, wie weit das Mittelgelenk aus der gestreckten Lage
// knickt. Beim starren Robot-Rig (keine Vertex-Gewichte) verhindert das
// klaffende Luecken zwischen Ober- und Unterschenkel.
inline TwoBoneResult solveTwoBone(const glm::vec3& root,
                                  const glm::vec3& mid,
                                  const glm::vec3& tip,
                                  const glm::vec3& target,
                                  float maxBendRad) {
    TwoBoneResult result;
    const glm::vec3 upper = mid - root;
    const glm::vec3 lower = tip - mid;
    const float l1 = glm::length(upper);
    const float l2 = glm::length(lower);
    if (l1 < 1e-5f || l2 < 1e-5f) return result;

    const glm::vec3 toTarget = target - root;
    float distance = glm::length(toTarget);
    if (distance < 1e-5f) return result;
    const glm::vec3 direction = toTarget / distance;

    // Reichweite begrenzen: ganz gestreckt nach oben, maximale Beuge nach unten.
    const float maxReach = (l1 + l2) * 0.9999f;
    const float bendInterior = glm::pi<float>() - maxBendRad; // Innenwinkel am Knie
    const float minReach = std::sqrt(std::max(0.0f,
        l1 * l1 + l2 * l2 - 2.0f * l1 * l2 * std::cos(bendInterior)));
    distance = glm::clamp(distance, std::max(minReach, 1e-4f), maxReach);

    // Beugeebene aus der AKTUELLEN Pose nehmen: so bleibt die Knierichtung
    // erhalten (Knie zeigt weiter nach vorne), ohne separaten Pole-Vector.
    glm::vec3 axis = glm::cross(upper, lower);
    if (glm::dot(axis, axis) < 1e-10f) {
        // Bein gestreckt: Ebene aus Zielrichtung und Oberschenkel aufspannen.
        axis = glm::cross(direction, upper);
        if (glm::dot(axis, axis) < 1e-10f)
            axis = glm::cross(direction, glm::vec3(0.0f, 0.0f, 1.0f));
        if (glm::dot(axis, axis) < 1e-10f) return result;
    }
    axis = glm::normalize(axis);

    // Kosinussatz: Winkel zwischen Zielrichtung und Oberschenkel.
    const float cosRoot = glm::clamp(
        (distance * distance + l1 * l1 - l2 * l2) / (2.0f * distance * l1),
        -1.0f, 1.0f);
    const float rootAngle = std::acos(cosRoot);

    // Von den zwei Spiegelloesungen die nehmen, die der bisherigen Pose naeher
    // ist — sonst knickt das Knie nach hinten.
    const glm::vec3 upperDir = glm::normalize(upper);
    const glm::vec3 candidateA = glm::angleAxis(rootAngle, axis) * direction;
    const glm::vec3 candidateB = glm::angleAxis(-rootAngle, axis) * direction;
    const glm::vec3 newUpperDir =
        glm::dot(candidateA, upperDir) >= glm::dot(candidateB, upperDir)
            ? candidateA : candidateB;

    const glm::vec3 newMid = root + newUpperDir * l1;
    const glm::vec3 newTip = root + direction * distance;

    result.rootDelta = rotationBetween(upperDir, newUpperDir);
    const glm::vec3 carriedLower = result.rootDelta * glm::normalize(lower);
    result.midDelta = rotationBetween(carriedLower, glm::normalize(newTip - newMid));
    result.valid = true;
    return result;
}

} // namespace ik
