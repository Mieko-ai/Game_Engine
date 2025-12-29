//
// Created by Konstantin on 20.12.2025.
//
#pragma once
#include <string>

#include "ShaderLibary.h"
#include "TextureManager.h"
#include "Ecs/EcsComponents.h"
#include "ecs/SparseSet.h"


struct StylesheetResourses {
    std::string meshname = "quad";
    ShaderType shaderID = ShaderType::NONE;
    glm::vec4 color = glm::vec4(1.0f);
    std::string name = "player.style";
    glm::vec3 scale = glm::vec3(1.0f);
    glm::vec4 rotation = glm::vec4(0.0f,0.0f,0.0f,1.0f);
    bool useTexture = false;
    TextureHandle texture_handle;
    ecs::AnimationSet animationSet = ecs::AnimationSet{};

};

struct LoadRequest {
    Entity entityId;
    std::string path;
    glm::vec3 position;
};

struct LoadResult {
    Entity entityId  = ecs::kInvalidIndex;
    StylesheetResourses loadedResources; // CPU-Daten
    glm::vec3 position  = glm::vec3(0.0f);

    ecs::CollisionDetector loadedCollider{LAYER_ENTITY, LAYER_PLAYER, ColliderType::Hitbox};
    ecs::Rigidbody loadedRigidbody{};

    std::string errorMsg = "Daten noch nicht initializiert";
};

struct GpuLoadRequest {
    Entity entityId;
    std::string mesh_path;
    TextureHandle texture_handle;
    ecs::AnimationSet animation_set;

    std::string errorMsg;
    bool valid = true;
};

struct GpuWorldUpdate {
    explicit GpuWorldUpdate(Entity id = 0) : entityId(id) {}

    Entity entityId;
    MeshID meshId{0};
    TextureHandle textureHandle{0};
    int baseLayer{0};
    int frameCount{0};
    ecs::AnimationSet animationSet{};
    std::string errorMsg{};
    bool valid{false};
};



