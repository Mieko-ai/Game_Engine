//
// Created by Konstantin on 20.12.2025.
//
#pragma once
#include <string>
#include <unordered_map>

#include "magic_enum.hpp"
#include "ShaderLibary.h"
#include "TextureManager.h"
#include "Ecs/EcsComponents.h"
#include "ecs/SparseSet.h"


#include <optional>

#include "ecs/EcsDatenbank.h"

template<typename ComponentType, typename RawType>
void addToSparseSetIfPresent(
    ecs::SparseSet<ComponentType> &sparseSet,
    Entity entity,
    const std::optional<RawType> &data) {
    if (data.has_value())
        sparseSet.insert_or_assign(entity, ComponentType{*data});
}

struct StylesheetResourses {
    std::optional<MeshHandle> mesh_handle;
    std::optional<ShaderType> shaderID;
    glm::vec4 color = glm::vec4(1.0f);
    std::optional<std::string> group;
    std::optional<std::string> name;
    glm::vec3 scale = glm::vec3(1.0f);
    bool useTexture = false;
    std::optional<TextureHandle> texture_handle;
    std::optional<ecs::AnimationSet>      animationSet;
    std::optional<ecs::BehaviorComponent> behavior;
    std::optional<float> health;
    std::unordered_map<std::string, std::string> animationSoundPaths; // clip → Dateipfad

    void applyToDatabase(Entity entity, ecs::EcsDatenbank &database) const {
        addToSparseSetIfPresent(database.shader_key, entity, shaderID); // ShaderType  -> ShaderId
        addToSparseSetIfPresent(database.colors, entity, std::optional<ecs::Color>{ecs::Color{color}});
        addToSparseSetIfPresent(database.animation, entity, animationSet);
        addToSparseSetIfPresent(database.group, entity, group); // string -> Group
        addToSparseSetIfPresent(database.nameTag, entity, name); // string -> NameTag
        addToSparseSetIfPresent(database.mesh_handle, entity, mesh_handle);
        addToSparseSetIfPresent(database.behaviors,   entity, behavior);
        database.transforms.set(entity).scale *= scale;

        if (useTexture && texture_handle.has_value()) {
            ecs::TextureComponent texComp;
            texComp.handle = *texture_handle;
            texComp.baseLayer = TextureManager::getBaseLayerFromHandle(*texture_handle);
            texComp.layerFromBase = 0;  // Wird von Animation aktualisiert
            texComp.frameCountTotal = 0;  // Optional

            database.textures.insert_or_assign(entity, texComp);
            database.useTextures.insert_or_assign(entity, ecs::UseTexture{true});
        }

        if (health.has_value())
            database.health.setHealth(entity, *health, database);
    }
};

struct OptionsheetRessourses {
    std::string styleSheet_file = "empty";
    glm::vec3 scale = glm::vec3(1.0f);
    std::optional<ecs::Rigidbody> rigidbody;
    std::optional<ecs::CollisionBody> collision_body;
    bool visible = false;

    void applyToDatabase(Entity entity, ecs::EcsDatenbank &database) const {
        addToSparseSetIfPresent(database.rigidbodies, entity, rigidbody);
        addToSparseSetIfPresent(database.colliders, entity, collision_body);



        database.transforms.get(entity).scale *= scale;

    }
};

struct LoadRequest {
    Entity entityId = kInvalidEntity;
    std::optional<glm::vec3> pos;
    std::string szene_File = "empty";
    std::string optionSheet_File = "empty";
};

struct LoadResult {
    Entity entityId = kInvalidEntity;
    std::optional<glm::vec3> pos;
    StylesheetResourses stylesheet_resources;
    OptionsheetRessourses optionsheet_resources;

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
    explicit GpuWorldUpdate(Entity id = 0) : entityId(id) {
    }

    Entity entityId;
    MeshID meshId{0};
    TextureHandle textureHandle{0};
    int baseLayer{0};
    int frameCount{0};
    ecs::AnimationSet animationSet{};
    std::string errorMsg{};
    bool valid{false};
};
