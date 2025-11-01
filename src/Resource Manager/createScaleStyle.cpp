// Created by Konstantin on 28.10.2025.

#include "createScaleStyle.h"
#include <optional>

#include "core/Camera.h"
#include "core/Camera.h"
#include "core/Camera.h"
#include "core/Camera.h"
#include "glm/vec3.hpp"

// Wandelt entweder float oder int in float um, wenn vorhanden
bool createScaleStyle::readFloatOrIntAsFloat(const StyleMap& styleMap,
                                             const std::string& keyName,
                                             float& outValue) {
    // Erst versuchen als float zu lesen
    if (auto valueAsFloat = StyleParser::get<float>(styleMap, keyName)) {
        outValue = *valueAsFloat;
        return true;
    }
    // Dann als int versuchen
    if (auto valueAsInt = StyleParser::get<int>(styleMap, keyName)) {
        outValue = static_cast<float>(*valueAsInt);
        return true;
    }
    // nichts gefunden
    return false;
}

glm::vec3 createScaleStyle::extractScaleFromStyle(const StyleMap &styleMap, float value) {
    // Schritt 0: Standard = (1,1,1)
    glm::vec3 finalScale(value);

    // Schritt 1: globalen uniformen Scale lesen ("scale")
    // Beispiel in .style:
    // scale = 2
    // -> finalScale = (2,2,2)
    float uniformScaleValue = 1.0f;
    if (readFloatOrIntAsFloat(styleMap, "scale", uniformScaleValue)) {
        finalScale = glm::vec3(uniformScaleValue);
    }

    // Schritt 2: einzelne Achsen überschreiben, wenn vorhanden
    // scale.x
    float axisValue = 0.0f;
    if (readFloatOrIntAsFloat(styleMap, "scale.x", axisValue)) {
        finalScale.x = axisValue;
    }
    // scale.y
    if (readFloatOrIntAsFloat(styleMap, "scale.y", axisValue)) {
        finalScale.y = axisValue;
    }
    // scale.z
    if (readFloatOrIntAsFloat(styleMap, "scale.z", axisValue)) {
        finalScale.z = axisValue;
    }

    // Ergebnis zurückgeben
    return finalScale;
}
