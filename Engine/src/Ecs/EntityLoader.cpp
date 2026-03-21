//
// Created by Konstantin on 16.11.2025.
//

#include "EntityLoader.h"

#include "world/WorldBase.h"

#include <iostream>

#include "Resources/TextureManager.h"
#include "Resources/EntityRessourceLoader/ResourceLoader.h"


LoadResult EntityLoader::prepareComponents(LoadRequest request) {

    OptionsheetRessourses options = ResourceLoader{}.loadOptions(request.optionSheet_File);
    StylesheetResourses   style   = ResourceLoader{}.loadStyle(options.styleSheet_file);

    LoadResult loadResult{};
    loadResult.optionsheet_resources = options;
    loadResult.stylesheet_resources = style;
    loadResult.errorMsg ="";
    loadResult.entityId = request.entityId;
    if (request.pos.has_value()) {
        loadResult.pos = request.pos.value();
    }

    return loadResult;
}

void EntityLoader::commitToWorld(LoadResult result, EcsDatenbank &ecs_datenbank_ptr) {
    Entity entity = result.entityId;
    if (entity == -1) {
        entity = ecs_datenbank_ptr.entityManager.createEntity();
    }
    result.stylesheet_resources.applyToDatabase(entity, ecs_datenbank_ptr);
    result.optionsheet_resources.applyToDatabase(entity, ecs_datenbank_ptr);
    if (result.pos.has_value()) {
        ecs_datenbank_ptr.transforms.get(entity).position = result.pos.value();
    }
    std::cout << "TextureHandle: " << result.stylesheet_resources.texture_handle.value() << "\tTextureID: " << TextureManager::getTextureIDFromHandle(result.stylesheet_resources.texture_handle.value()) << std::endl;
}

void EntityLoader::loadEntityBlocking(LoadRequest request, EcsDatenbank &world_entities) {
    LoadResult result = prepareComponents(request);
    if (!result.errorMsg.empty()) {
        std::cerr << "Entity " << request.entityId << " could not be loaded: "
                << result.errorMsg << "\n";
    }
    commitToWorld(result, world_entities);
}

