// Created by Konstantin on 28.10.2025.

#pragma once

#include "glm/vec3.hpp"
#include "core/StyleParser.h"

// Diese Klasse kapselt nur das Rausziehen vom Scale aus dem Style.
// Idee: getrennt halten wie bei Animation -> klarer und wiederverwendbar.
class createScaleStyle {
public:
    // Liest scale.* keys aus dem StyleMap und gibt einen glm::vec3 zurück.
    // Default ist (1,1,1).
    //
    // Unterstützte Keys:
    //  scale            (float oder int)  -> uniform scale für x,y,z
    //  scale.x / scale.y / scale.z (float oder int) -> einzelne Achsen
    //
    // Priorität:
    //  1. Starte mit (1,1,1)
    //  2. Falls "scale" gesetzt ist -> alle drei Achsen = scale
    //  3. Falls scale.x / y / z gesetzt sind -> überschreiben jeweils die Achse
    static glm::vec3 extractScaleFromStyle(const StyleMap &styleMap, float value);

private:
    // kleine Hilfsfunktion um generisch "scale.x" etc. als float zu holen
    static bool readFloatOrIntAsFloat(const StyleMap& styleMap,
                                      const std::string& keyName,
                                      float& outValue);
};
