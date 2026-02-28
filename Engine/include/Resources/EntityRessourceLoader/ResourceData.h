#pragma once
#include <string>
#include <optional>
#include <unordered_map>
#include <vector>

#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include "Ecs/Components.h"          // CollisionBody, Rigidbody, AnimationSet …
#include "Resources/ShaderLibrary.h" // ShaderType
#include "Resources/TextureManager.h"// TextureHandle

// ─────────────────────────────────────────────────────────────────────────────
//  Reine Datenklassen – keine Logik, nur Felder
// ─────────────────────────────────────────────────────────────────────────────

struct PhysicsResource {
    float mass          = 1.0f;
    float linearDamping = 0.02f;
    bool  useGravity    = true;
};

struct CollisionResource {
    CollisionLayer          layer = LAYER_ENTITY;
    uint32_t                mask  = 0;
    ColliderType            type  = ColliderType::Solid;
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
