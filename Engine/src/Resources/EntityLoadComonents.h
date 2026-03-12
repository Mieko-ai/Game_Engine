//
// Created by Konstantin on 20.12.2025.
//
#pragma once
#include <string>

#include "magic_enum.hpp"
#include "ShaderLibary.h"
#include "TextureManager.h"
#include "Ecs/EcsComponents.h"
#include "ecs/SparseSet.h"


#include <optional>

#include "ecs/EcsDatenbank.h"

template<typename ComponentType, typename RawType>
void addToSparseSetIfPresent(
    ecs::SparseSet<ComponentType>& sparseSet,
    Entity entity,
    const std::optional<RawType>& data)
{

    if (data.has_value())
        sparseSet.insert_or_assign(entity, ComponentType{*data});
}

struct StylesheetResourses {
    std::optional<MeshHandle>        mesh_handle;
    std::optional<ShaderType>        shaderID;
    glm::vec4                        color    = glm::vec4(1.0f);
    std::optional<std::string>       group;
    std::optional<std::string>       name;
    glm::vec3                        scale    = glm::vec3(1.0f);
    bool                             useTexture = false;
    std::optional<TextureHandle>     texture_handle;
    std::optional<ecs::AnimationSet> animationSet;

    void applyToDatabase(Entity entity, ecs::EcsDatenbank& database) const {
        addToSparseSetIfPresent(database.shader_key,  entity, shaderID);       // ShaderType  -> ShaderId
        addToSparseSetIfPresent(database.colors,      entity, std::optional<ecs::Color>{ecs::Color{color}});
        addToSparseSetIfPresent(database.animation_set,  entity, animationSet);
        addToSparseSetIfPresent(database.group,       entity, group);           // string -> Group
        addToSparseSetIfPresent(database.nameTag,     entity, name);            // string -> NameTag
        addToSparseSetIfPresent(database.mesh_handle,     entity, mesh_handle);


        database.transforms.set(entity).scale = scale;

        if (useTexture && texture_handle.has_value()) {
            addToSparseSetIfPresent(database.texture_handle, entity, texture_handle); // -> Texture_Handle
            database.useTextures.insert_or_assign(entity, ecs::UseTexture{true});
        }

        std::cout << "[applyToDatabase] entity=" << entity
          << " animationSet=" << (animationSet.has_value() ? "YES clips=" + std::to_string(animationSet->clips.size()) : "NO")
          << " defaultClip=" << (animationSet.has_value() ? animationSet->defaultClipName : "-")
          << " hasAnimInDB=" << database.animation_set.has(entity)
          << "\n";
    }
};

struct OptionsheetRessourses {
    std::string                       styleSheet_file = "empty";
    std::optional<glm::vec3>          scale;
    std::optional<ecs::Rigidbody>     rigidbody;
    std::optional<ecs::CollisionBody> collision_body;
    bool                              visible = false;

    void applyToDatabase(Entity entity, ecs::EcsDatenbank& database) const {
        addToSparseSetIfPresent(database.rigidbodies, entity, rigidbody);
        addToSparseSetIfPresent(database.colliders,   entity, collision_body);

        if (scale.has_value())
            database.transforms.set(entity).scale = *scale;
    }
};
struct LoadRequest {
    Entity entityId = kInvalidEntity;
    std::string szene_File = "empty";
    std::string optionSheet_File = "empty";
};

struct  LoadResult {
    Entity entityId  = kInvalidEntity;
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



