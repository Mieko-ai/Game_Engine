#pragma once
#include <string>
#include <optional>
#include <unordered_map>
#include <vector>

#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include "Ecs/EcsComponents.h"        // für CollisionLayer, ColliderType, Box, Sphere
#include "Resources/ShaderLibary.h"   // für ShaderType

// ─────────────────────────────────────────────────────────────────────────────
//  Reine Datenklassen – keine Logik, nur Felder
// ─────────────────────────────────────────────────────────────────────────────

struct PhysicsResource {
    float mass          = 1.0f;
    float linearDamping = 0.02f;
    bool  useGravity    = true;
};

struct CollisionResource {
    CollisionLayer          layer;
    uint32_t                mask;
    ColliderType            type;
    std::vector<Box>        boxes;
    std::vector<Sphere>     spheres;
};

struct AnimationClipResource {
    int   startFrameIndex = 0;
    int   frameCount      = 0;
    float framesPerSecond = 10.0f;
};

struct AnimationResource {
    std::unordered_map<std::string, AnimationClipResource> clips;
    std::string defaultClipName;
};

struct TextureResource {
    std::string path;
    int         width      = 0;
    int         height     = 0;
    int         frameCount = 0;
    int         handle     = -1; // TextureManager-Handle nach dem Laden
};

// ─────────────────────────────────────────────────────────────────────────────
//  Zusammengesetzte Ressourcen
// ─────────────────────────────────────────────────────────────────────────────

struct StyleResources {
    ShaderType              shaderID   = ShaderType::NONE;
    TextureResource         texture;
    glm::vec3               scale      = glm::vec3(1.0f);
    glm::vec4               color      = glm::vec4(1.0f);
    AnimationResource       animation;
    bool                    useTexture = false;
    std::string             group;
};

struct OptionsResources {
    std::string                     stylesheetReference;
    bool                            visible = true;
    std::optional<glm::vec3>        scale;
    std::optional<PhysicsResource>  physics;
    std::optional<CollisionResource> collision;
};

// ─────────────────────────────────────────────────────────────────────────────
//  EntityDescription – Ein Entity aus einer .scene Datei
// ─────────────────────────────────────────────────────────────────────────────
struct EntityDescription {
    std::string entityName;          // z.B. "wall_02"
    std::string optionFile;          // z.B. "assets/objekte/wall_02.option"
    glm::vec3   position  = glm::vec3(0.0f);
    glm::vec3   rotation  = glm::vec3(0.0f);  // Euler angles in radians
    glm::vec3   scale     = glm::vec3(1.0f);
};

// ─────────────────────────────────────────────────────────────────────────────
//  SceneResources – Alle Daten aus einer .scene Datei
// ─────────────────────────────────────────────────────────────────────────────
struct SceneResources {
    std::string sceneName;
    glm::vec3   gravity = glm::vec3(0.0f, -9.8f, 0.0f);
    std::vector<EntityDescription> entities;
};
