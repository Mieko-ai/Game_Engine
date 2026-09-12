#pragma once
#include <string>
#include <vector>

#include <glm/vec3.hpp>

#include "resources/ShaderLibary/ShaderLibary.h"

// ─────────────────────────────────────────────────────────────────────────────
//  Reine Datenklassen – keine Logik, nur Felder
// ─────────────────────────────────────────────────────────────────────────────

struct TextureResource {
    std::string path;
    int         width      = 0;
    int         height     = 0;
    int         frameCount = 0;
    int         handle     = -1;
};

// ─────────────────────────────────────────────────────────────────────────────
//  EntityDescription – ein Entity aus einer .scene-Datei
// ─────────────────────────────────────────────────────────────────────────────
struct EntityDescription {
    std::string entityName;
    std::string optionFile;
    glm::vec3   position  = glm::vec3(0.0f);
    glm::vec3   rotation  = glm::vec3(0.0f);
    glm::vec3   scale     = glm::vec3(1.0f);
};

// ─────────────────────────────────────────────────────────────────────────────
//  SceneResources – alle Daten aus einer .scene-Datei
// ─────────────────────────────────────────────────────────────────────────────
struct SceneResources {
    std::string sceneName;
    glm::vec3   gravity = glm::vec3(0.0f, -9.8f, 0.0f);
    std::vector<EntityDescription> entities;
};
