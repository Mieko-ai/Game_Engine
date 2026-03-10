//
// Created by Konstantin on 16.11.2025.
//

#ifndef GAME_ENVIROMENT_ENTITY_LOADER_H
#define GAME_ENVIROMENT_ENTITY_LOADER_H
#include "Ecs/EcsDatenbank.h"
#include "Resources/EntityLoadComonents.h"


class EntityLoader {
public:

    LoadResult prepareComponents(LoadRequest request);
    void commitToWorld(LoadResult result, ecs::EcsDatenbank &ecs_datenbank_ptr);

    void loadEntityBlocking(LoadRequest request, ecs::EcsDatenbank &world_entities);

};


#endif //GAME_ENVIROMENT_ENTITY_LOADER_H
