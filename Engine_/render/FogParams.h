#pragma once
#include <glm/glm.hpp>

namespace render {

// Distanz-Fog Richtung Skybox-Horizont: blendet ferne Geometrie in die Fog-Farbe,
// verdeckt LOD-Wechsel und den Weltrand. `end` muss unter der Far-Plane bleiben —
// beide werden in TerrainWorld zentral aus renderDistanceChunks_ abgeleitet.
//
// Zweistufig ("in Stufen"): zusätzlich zur Horizont-Rampe (start→end, erreicht 1)
// eine HAZE-Rampe, die früher einsetzt und bei hazeMax sättigt. Sie legt sich als
// Dunstschleier über das grobe LOD hinter dem Nahband, OHNE die Fernsicht ganz
// zuzuziehen — Silhouetten bleiben bis zur Horizont-Rampe erkennbar. Der Shader
// kombiniert beide Schichten multiplikativ: fog = 1 - (1-haze)·(1-fern).
struct FogParams {
    glm::vec3 color{0.62f, 0.70f, 0.80f};
    float start = 1.0e8f; // Defaults = praktisch kein Fog
    float end   = 2.0e8f;
    float hazeStart = 1.0e8f;
    float hazeEnd   = 2.0e8f;
    float hazeMax   = 0.0f; // 0 = Haze-Schicht aus (exakt altes Verhalten)
};

} // namespace render
