//
// Created by Konstantin on 16.11.2025.
//

#include "EntityLoader.h"

#include <iostream>

#include "Resources/TextureManager.h"
#include "Resources/EntityRessourceLoader/ResourceLoader.h"
#include "Resources/audio/audio.h"


// ─────────────────────────────────────────────────────────────────────────────
//  prepareComponents  – läuft im Hintergrundthread
// ─────────────────────────────────────────────────────────────────────────────

LoadResult EntityLoader::prepareComponents(LoadRequest request) {
    LoadResult loadResult{};
    loadResult.errorMsg = "";
    loadResult.entityId = request.entityId;
    if (request.pos.has_value())
        loadResult.pos = request.pos.value();

    try {
        ResourceLoader loader;
        const std::string& path = request.style_tag;

        // JSON-Dateien → neues einheitliches System
        // Alte .option-Dateien (Legacy) → zweistufiger Loader
        bool isJson = path.size() > 5 && path.substr(path.size() - 5) == ".json";
        if (isJson) {
            loadResult.resources = loader.loadEntity(path);
        } else {
            // Legacy: .option → .style zweistufig
            OptionsheetRessourses optRes = loader.loadOptions(path);
            StylesheetResourses   styRes = loader.loadStyle(optRes.styleSheet_file);

            EntityResources& res = loadResult.resources;
            res.mesh_handle         = styRes.mesh_handle;
            res.shaderID            = styRes.shaderID;
            res.color               = styRes.color;
            if (styRes.group && !styRes.group->empty())  res.group = styRes.group;
            if (styRes.name  && !styRes.name->empty())   res.name  = styRes.name;
            res.scale               = styRes.scale * optRes.scale;
            res.visible             = optRes.visible;
            res.useTexture          = styRes.useTexture;
            res.texture_handle      = styRes.texture_handle;
            res.animationSet        = styRes.animationSet;
            res.animationSoundPaths = styRes.animationSoundPaths;
            res.behavior            = styRes.behavior;
            res.health              = styRes.health;
            res.rigidbody           = optRes.rigidbody;
            res.collision_body      = optRes.collision_body;
        }
    } catch (const std::exception& e) {
        loadResult.errorMsg = e.what();
    }

    return loadResult;
}

// ─────────────────────────────────────────────────────────────────────────────
//  commitToWorld  – flecs (neues System)
// ─────────────────────────────────────────────────────────────────────────────

void EntityLoader::commitToWorld(LoadResult result, flecs::world& world) {
    flecs::entity entity = (result.entityId == kInvalidEntity || result.entityId == -1)
        ? world.entity()
        : world.entity(static_cast<flecs::entity_t>(result.entityId));

    result.resources.applyToWorld(entity);

    if (result.pos.has_value()) {
        if (!entity.has<ecs::Transformation>())
            entity.set<ecs::Transformation>(ecs::Transformation{});
        entity.get_mut<ecs::Transformation>().position = result.pos.value();
    }

    const auto& soundPaths = result.resources.animationSoundPaths;
    if (!soundPaths.empty()) {
        ecs::AnimationSoundMap soundMap;
        for (const auto& [clipName, path] : soundPaths) {
            SoundID id = audio::load_sound(path);
            if (id != INVALID_SOUND_ID)
                soundMap.clipSounds[clipName] = id;
        }
        entity.set<ecs::AnimationSoundMap>(std::move(soundMap));
    }
}

// ─────────────────────────────────────────────────────────────────────────────
//  commitToWorld  – EcsDatenbank (Legacy, für WorldBase_old)
// ─────────────────────────────────────────────────────────────────────────────

void EntityLoader::commitToWorld(LoadResult result, ecs::EcsDatenbank& db) {
    Entity entity = result.entityId;
    if (entity == kInvalidEntity || entity == -1)
        entity = db.entityManager.createEntity();

    const EntityResources& res = result.resources;

    if (res.shaderID.has_value())
        db.shader_key.insert_or_assign(entity, ecs::ShaderId{*res.shaderID});
    db.colors.insert_or_assign(entity, ecs::Color{res.color});
    if (res.group.has_value())
        db.group.insert_or_assign(entity, ecs::Group{*res.group});
    if (res.name.has_value())
        db.nameTag.insert_or_assign(entity, ecs::NameTag{*res.name});
    if (res.mesh_handle.has_value())
        db.mesh_handle.insert_or_assign(entity, *res.mesh_handle);
    if (res.animationSet.has_value())
        db.animation.insert_or_assign(entity, *res.animationSet);
    if (res.behavior.has_value())
        db.behaviors.insert_or_assign(entity, *res.behavior);
    if (res.rigidbody.has_value())
        db.rigidbodies.insert_or_assign(entity, *res.rigidbody);
    if (res.collision_body.has_value())
        db.colliders.insert_or_assign(entity, *res.collision_body);

    db.transforms.set(entity).scale *= res.scale;

    if (res.useTexture && res.texture_handle.has_value()) {
        ecs::TextureComponent texComp{};
        texComp.handle          = *res.texture_handle;
        texComp.baseLayer       = TextureManager::getBaseLayerFromHandle(*res.texture_handle);
        texComp.layerFromBase   = 0;
        texComp.frameCountTotal = 0;
        db.textures.insert_or_assign(entity, texComp);
        db.useTextures.insert_or_assign(entity, ecs::UseTexture{true});
    }

    if (res.health.has_value())
        db.health.setHealth(entity, *res.health, db);

    if (result.pos.has_value())
        db.transforms.get(entity).position = result.pos.value();

    if (!res.animationSoundPaths.empty()) {
        ecs::AnimationSoundMap soundMap;
        for (const auto& [clipName, path] : res.animationSoundPaths) {
            SoundID id = audio::load_sound(path);
            if (id != INVALID_SOUND_ID)
                soundMap.clipSounds[clipName] = id;
        }
        db.animationSounds.insert_or_assign(entity, std::move(soundMap));
    }
}

// ─────────────────────────────────────────────────────────────────────────────
//  loadEntityBlocking
// ─────────────────────────────────────────────────────────────────────────────

void EntityLoader::loadEntityBlocking(LoadRequest request, flecs::world& world) {
    LoadResult result = prepareComponents(request);
    if (!result.errorMsg.empty())
        std::cerr << "Entity " << request.entityId << " konnte nicht geladen werden: "
                  << result.errorMsg << "\n";
    commitToWorld(result, world);
}

void EntityLoader::loadEntityBlocking(LoadRequest request, ecs::EcsDatenbank& world_entities) {
    LoadResult result = prepareComponents(request);
    if (!result.errorMsg.empty())
        std::cerr << "Entity " << request.entityId << " konnte nicht geladen werden: "
                  << result.errorMsg << "\n";
    commitToWorld(result, world_entities);
}