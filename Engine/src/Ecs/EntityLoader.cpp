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


    return loadResult;
}

void EntityLoader::commitToWorld(LoadResult result, EcsDatenbank &ecs_datenbank_ptr) {
    Entity entity = result.entityId;
    result.stylesheet_resources.applyToDatabase(entity, ecs_datenbank_ptr);
    result.optionsheet_resources.applyToDatabase(entity, ecs_datenbank_ptr);
}

void EntityLoader::loadEntityBlocking(LoadRequest request, EcsDatenbank &world_entities) {
    LoadResult result = prepareComponents(request);
    if (!result.errorMsg.empty()) {
        std::cerr << "Entity " << request.entityId << " could not be loaded: "
                << result.errorMsg << "\n";
    }
    commitToWorld(result, world_entities);
}

