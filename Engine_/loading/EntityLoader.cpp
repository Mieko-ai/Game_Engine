#include "loading/EntityLoader.h"

#include <iostream>

#include "../resources/TexturLibary/TextureManager.h"
#include "resources/ResourceLoader.h"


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

        bool isJson = path.size() > 5 && path.substr(path.size() - 5) == ".json";
        if (isJson) {
            loadResult.resources = loader.loadEntity(path);
        } else {
            // Nur noch der einheitliche JSON-Pfad wird unterstützt (Option-Sheet raus).
            throw std::runtime_error("Nur .json-Assets werden geladen: " + path);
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
    flecs::entity entity = (result.entityId == kInvalidEntity || result.entityId == 0)
        ? world.entity()
        : world.entity(static_cast<flecs::entity_t>(result.entityId));

    result.resources.applyToWorld(entity);

    if (result.pos.has_value()) {
        if (!entity.has<ecs::Transformation>())
            entity.set<ecs::Transformation>(ecs::Transformation{});
        entity.get_mut<ecs::Transformation>().position = result.pos.value();
    }

    //Todo Hier Sound und so noch nicht gemacht
    /*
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
    */
}

// ─────────────────────────────────────────────────────────────────────────────
//  commitToWorld  – EcsDatenbank (Legacy, für WorldBase_old)
// ─────────────────────────────────────────────────────────────────────────────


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

