//
// Created by Konstantin on 31.03.2026.
//

#ifndef GAME_ENGINE_HEALTHSYSTEM_H
#define GAME_ENGINE_HEALTHSYSTEM_H
#include "Physiks/CollisionSystem.h"

inline void useHealth(ecs::EcsDatenbank &world, float deltaTime) {
    for (auto [attacker, victim] : getCollisions(world, ColliderType::Attackbox, ColliderType::Hitbox)) {
        if (world.health.has(victim)) {
            ecs::Health& health = world.health.get(victim);
            health -= 1; // Todo resistens order schaden hinzufügen
            Entity entity = health.healthpoints.top();
            world.destroyEntity(entity);
        }
    }
}

inline void applyHealth(ecs::EcsDatenbank &world, float deltaTime, Entity entityID) {

}
#endif //GAME_ENGINE_HEALTHSYSTEM_H
