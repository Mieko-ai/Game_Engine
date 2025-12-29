//
// Created by Konstantin on 16.11.2025.
//

#ifndef GAME_ENVIROMENT_ENTITY_LOADER_H
#define GAME_ENVIROMENT_ENTITY_LOADER_H
#include "Ecs/EcsDatenbank.h"
#include "Resources/EntityLoadComonents.h"


class EntityLoader {
public:
    GpuLoadRequest loadEntity(LoadRequest request, ecs::EcsDatenbank &world_entities_ptr);

    void loadWholeEntity(LoadRequest request, ecs::EcsDatenbank &world_entities);


    GpuLoadRequest insertCPUDataAndGetGPUrequest(LoadResult result, ecs::EcsDatenbank &world_entities_ptr);

    LoadResult loadCpuEntity(LoadRequest request);

    [[nodiscard]] GpuWorldUpdate loadGpuEntity(GpuLoadRequest request);
    void applyGpuUpdate(const GpuWorldUpdate& update, ecs::EcsDatenbank& world_entities_ptr);

};


#endif //GAME_ENVIROMENT_ENTITY_LOADER_H
