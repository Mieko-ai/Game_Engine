//
// Created by Konstantin on 14.09.2025.
//

#ifndef GAME_ENVIROMENT_CREATEENTITY_H
#define GAME_ENVIROMENT_CREATEENTITY_H
#include "../../src/Resources/EntityLoadComonents.h"
#include "ecs/EcsDatenbank.h"
#include "../../src/ecs/EntityLoader.h"
#include "core/StyleParser.h"

class CreateEntity {
public:
    static StylesheetResourses createEntityFromStyle(const std::string &stylePath);

    template<typename... Options>
    static void configureEntityAndLoad(Entity entity, ecs::EcsDatenbank &ecs_datenbank, std::string StyleSheet,
                                       glm::vec3 pos, Options &&... options) {
        //Todo  configureEntityAndLoad Loding Thread
    }

    template<typename... Options>
    static void configureEntityandCreate(Entity entity, ecs::EcsDatenbank &ecs_datenbank, std::string StyleSheet,
                                         glm::vec3 pos, Options &&... options) {
        //SPieler
        LoadRequest req;

        req.position = pos;
        req.entityId = entity;
        req.path = StyleSheet;

        EntityLoader enty_loader;
        GpuLoadRequest gpu = enty_loader.loadEntity(req, ecs_datenbank);
        GpuWorldUpdate gpuUpdate = enty_loader.loadGpuEntity(gpu);
        enty_loader.applyGpuUpdate(gpuUpdate, ecs_datenbank);


        (applyOption(entity, ecs_datenbank, std::forward<Options>(options)), ...);
    }


    static void applyOption(Entity entity, ecs::EcsDatenbank &ecsDatabase, ecs::CollisionDetector &&option) {
        ecsDatabase.colliders.insert_or_assign(entity, option);
    }

    static void applyOption(Entity entity, ecs::EcsDatenbank &ecsDatabase, ecs::Rigidbody &&option) {
        ecsDatabase.rigidbodies.insert(entity, option);
    }

    static void applyOption(Entity entity, ecs::EcsDatenbank &ecsDatabase, ecs::Color &&option) {
        ecsDatabase.colors.insert_or_assign(entity, option);
    }

    static void applyOption(Entity entity, ecs::EcsDatenbank &ecsDatabase, Box &&option) {
        if (!ecsDatabase.colliders.has(entity)) return;
        ecsDatabase.colliders.get(entity).boxes.push_back(option);
    }


    static void applyOption(Entity entity, ecs::EcsDatenbank &ecsDatabase, Sphere &&option) {
        if (!ecsDatabase.colliders.has(entity)) return;
        ecsDatabase.colliders.get(entity).spheres.push_back(option);
    }

private:
    static bool readFloatOrIntAsFloat(const StyleMap &styleMap, const std::string &keyName, float &outValue);

    static bool stringStartsWith(const std::string &full, const std::string &prefix);

    static bool splitOnce(const std::string &text, char delimiter, std::string &leftOut, std::string &rightOut);

    static ecs::AnimationSet extractAnimationSetFromStyle(const StyleMap &styleMap);

    static glm::vec3 extractScaleFromStyle(const StyleMap &styleMap, float value);
};


#endif //GAME_ENVIROMENT_CREATEENTITY_H
