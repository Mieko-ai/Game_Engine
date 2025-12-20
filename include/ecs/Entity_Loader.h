//
// Created by Konstantin on 16.11.2025.
//

#ifndef GAME_ENVIROMENT_ENTITY_LOADER_H
#define GAME_ENVIROMENT_ENTITY_LOADER_H
#include "Ecs_Datenbank.h"
#include "Resource Manager/EntityLoadType.h"


class Entity_Loader {
public:
    GpuLoadRequest loadEntity(LoadRequest request, ecs::Ecs_Datenbank &world_entities_ptr);

    void loadWholeEntity(LoadRequest request, ecs::Ecs_Datenbank &world_entities);


    GpuLoadRequest insertCPUData(LoadResult result, ecs::Ecs_Datenbank &world_entities_ptr);

    LoadResult loadCpuEntity(LoadRequest request);

    [[nodiscard]] GpuWorldUpdate loadGpuEntity(GpuLoadRequest request);
    void applyGpuUpdate(const GpuWorldUpdate& update, ecs::Ecs_Datenbank& world_entities_ptr);

};


#endif //GAME_ENVIROMENT_ENTITY_LOADER_H
