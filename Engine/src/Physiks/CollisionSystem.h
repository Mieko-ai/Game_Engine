// PhysicsStep.h (leichtgewichtig, ohne eigene Klasse)
#pragma once


#include "CollisionDetector.h"
#include "ecs/EcsComponents.h"
#include "ecs/EcsDatenbank.h"


inline void collisionEvents(EcsDatenbank &ecs_data, float deltaTime) {
    auto colliders = ecs_data.colliders.entities();
    //Todo die richtigen Colliders benutzten, nur die in der simulate distante; nicht jedes mit jedes vergleichen sonder nur umliegende chunks

    ecs_data.collisionEvents_Array.clear();
    ecs_data.collisionPairSet.clear();
    ecs_data.collidingEntities.clear();

    for (size_t i = 0; i < colliders.size(); ++i) {
        Entity entityA = colliders[i];
        for (size_t j = i + 1; j < colliders.size(); ++j) {
            Entity entityB = colliders[j];

            auto &colliderA = ecs_data.colliders.get(entityA);
            auto &colliderB = ecs_data.colliders.get(entityB);

            bool collisionAllowed =
                    (colliderA.mask & colliderB.layer) != 0 &&
                    (colliderB.mask & colliderA.layer) != 0;
            if (collisionAllowed) {
                CollisionEvent event{};
                if (ColliderLogic::checkCollision(entityA, entityB, ecs_data, event)) {
                    ecs_data.collisionEvents_Array.push_back(event);

                    // Paar normalisiert speichern (kleinere ID immer links)
                    Entity lo = std::min(entityA, entityB);
                    Entity hi = std::max(entityA, entityB);
                    ecs_data.collisionPairSet.insert((uint64_t)lo << 32 | (uint64_t)hi);
                    ecs_data.collidingEntities.insert(entityA);
                    ecs_data.collidingEntities.insert(entityB);
                }
            }
        }
    }
}
