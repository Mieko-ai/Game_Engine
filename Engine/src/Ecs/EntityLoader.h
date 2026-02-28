//
// Created by Konstantin on 16.11.2025.
//

#ifndef GAME_ENVIROMENT_ENTITY_LOADER_H
#define GAME_ENVIROMENT_ENTITY_LOADER_H
#include "Ecs/EcsDatenbank.h"
#include "Resources/EntityLoadComonents.h"


class EntityLoader {
public:
    GpuLoadRequest streamEntity(LoadRequest request, ecs::EcsDatenbank &world_entities_ptr);

    void loadEntityBlocking(LoadRequest request, ecs::EcsDatenbank &world_entities);


    GpuLoadRequest commitToWorld(LoadResult result, ecs::EcsDatenbank &world_entities_ptr);

    LoadResult prepareComponents(LoadRequest request);

    [[nodiscard]] GpuWorldUpdate uploadToGpu(GpuLoadRequest request);
    void applyGpuResult(const GpuWorldUpdate& update, ecs::EcsDatenbank& world_entities_ptr);

};


#endif //GAME_ENVIROMENT_ENTITY_LOADER_H
