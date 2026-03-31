//
// Created by Konstantin on 14.09.2025.
//

#include "CreateEntity.h"


#include "core/Loaderloop.h"
#include "core/StyleParser.h"
#include "ecs/EcsDatenbank.h"

using namespace ecs;



void CreateEntity::loadScene(std::string szene_file) {
    LoadRequest req;
    req.szene_File = szene_file;
    Loaderloop::enqueue_request(req);
}

void CreateEntity::loadEntity_Option(unsigned long long entity, ::std::string option_sheet, glm::vec3 positiion) {
    LoadRequest req;

    req.entityId = entity;
    req.optionSheet_File = option_sheet;
    req.pos = positiion;

    Loaderloop::enqueue_request(req);
}

void CreateEntity::loadEntity_Option(unsigned long long entity, ::std::string option_sheet) {
    LoadRequest req;

    req.entityId = entity;
    req.optionSheet_File = option_sheet;

    Loaderloop::enqueue_request(req);
}