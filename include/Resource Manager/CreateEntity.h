//
// Created by Konstantin on 14.09.2025.
//

#ifndef GAME_ENVIROMENT_CREATEENTITY_H
#define GAME_ENVIROMENT_CREATEENTITY_H
#include "EntityLoadType.h"
#include "ecs/Ecs_Datenbank.h"
#include "ecs/Entity_Loader.h"

class CreateEntity {

    public:

    static StylesheetResourses createEntityFromStyle(const std::string &stylePath);

    template<typename... Options>
    static void configureEntityandCreate(Entity entity, ecs::Ecs_Datenbank &ecs_datenbank, std::string StyleSheet,
                                         glm::vec3 pos, Options &&... options) {
        //SPieler
        LoadRequest req;
        req.position = pos;
        req.entityId = entity;
        req.path = StyleSheet;

        Entity_Loader enty_loader;
        GpuLoadRequest gpu = enty_loader.loadEntity(req, ecs_datenbank);
        GpuWorldUpdate gpuUpdate = enty_loader.loadGpuEntity(gpu);
        enty_loader.applyGpuUpdate(gpuUpdate, ecs_datenbank);


        (applyOption(entity, ecs_datenbank, std::forward<Options>(options)), ...);
    }


    static void applyOption(Entity entity, ecs::Ecs_Datenbank& ecsDatabase, ecs::Collider&& option) {
        ecsDatabase.colliders.insert_or_assign(entity, option);
    }

    static void applyOption(Entity entity, ecs::Ecs_Datenbank& ecsDatabase, ecs::Rigidbody&& option) {
        ecsDatabase.rigidbodies.insert(entity, option);
    }
    static void applyOption(Entity entity, ecs::Ecs_Datenbank& ecsDatabase, ecs::Color&& option) {
        ecsDatabase.colors.insert_or_assign(entity, option);
    }

    static void applyOption(Entity entity, ecs::Ecs_Datenbank& ecsDatabase, Box&& option) {
        if (!ecsDatabase.colliders.has(entity)) return;
        ecsDatabase.colliders.get(entity).boxes.push_back(option);
    }


    static void applyOption(Entity entity, ecs::Ecs_Datenbank& ecsDatabase, Sphere&& option) {
        if (!ecsDatabase.colliders.has(entity)) return;
        ecsDatabase.colliders.get(entity).spheres.push_back(option);
    }
};




#endif //GAME_ENVIROMENT_CREATEENTITY_H
