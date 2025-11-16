//
// Created by Konstantin on 16.11.2025.
//

#ifndef GAME_ENVIROMENT_ENTITY_LOADER_H
#define GAME_ENVIROMENT_ENTITY_LOADER_H
#include "glm/vec3.hpp"
#include "Resource Manager/CreateEntity.h"
#include "ecs/Components.h"
#include "../ecs/EntityManager.h"

struct LoadRequest {
    Entity entityId;
    std::string path;
    glm::vec3 position;
};

struct LoadResult {
    Entity entityId;
    StylesheetResourses loadedResources; // CPU-Daten
    glm::vec3 position;

    ecs::Collider loadedCollider;
    ecs::Rigidbody loadedRigidbody;

    std::vector<float> vertexFloats; // für Render (optional, noch leer)
    std::vector<uint32_t> indices;

    bool ok = true;
    std::string errorMsg;
};

struct GpuLoadRequest {
    Entity entityId;
    std::string mesh_path;
    TextureHandle texture_handle;
    ecs::AnimationSet animation_set;
};

class Entity_Loader {
public:
    GpuLoadRequest loadEntity(LoadRequest request, ecs::World_Entities &world_entities_ptr);

    void loadWholeEntity(LoadRequest request, ecs::World_Entities &world_entities);


    GpuLoadRequest insertCPUData(LoadResult result, ecs::World_Entities &world_entities_ptr);

    LoadResult loadCpuEntity(LoadRequest request);

    void loadGpuEntity(GpuLoadRequest request, ecs::World_Entities &world_entities_ptr);

};


#endif //GAME_ENVIROMENT_ENTITY_LOADER_H
