//
// Created by Konstantin on 14.09.2025.
//

#ifndef GAME_ENVIROMENT_CREATEENTITY_H
#define GAME_ENVIROMENT_CREATEENTITY_H
#include "ecs/EntityData.h"
#include "ecs/WorldEntitie.h"
#include "ecs/EntityManager.h"


class CreateEntity {

    public:
    static int createEntityFromStyle(ecs::WorldEntitie &world, ecs::EntityData &entity_data, EntityManager &em, const std::string &stylePath, std::string name);
};


#endif //GAME_ENVIROMENT_CREATEENTITY_H