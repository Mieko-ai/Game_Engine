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

void CreateEntity::loadEntity_withStyleTag(Entity entity, std::string style_tag, glm::vec3 positiion) {

    LoadRequest req;

    req.entityId = entity;
    req.style_tag = style_tag;
    req.pos = positiion;

    Loaderloop::enqueue_request(req);

}

void CreateEntity::loadEntity_withStyleTag(Entity entity, std::string style_tag) {
    LoadRequest req;

    req.entityId = entity;
    req.style_tag = style_tag;

    Loaderloop::enqueue_request(req);
}