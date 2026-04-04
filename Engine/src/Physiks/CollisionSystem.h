// PhysicsStep.h (leichtgewichtig, ohne eigene Klasse)
#pragma once


#include "CollisionDetector.h"
#include "ecs/EcsComponents.h"
#include "ecs/EcsDatenbank.h"


// Iteriert alle CollisionEvents und ruft callback(entityTypeA, entityTypeB, event) auf,
// wenn die Typen übereinstimmen — Reihenfolge wird automatisch normalisiert.
template<typename Callback>
inline void forEachCollision(
    const EcsDatenbank &ecs,
    ColliderType attacker,
    ColliderType victim,
    Callback &&callback)
{
    for (const CollisionEvent &ev : ecs.collisionEvents_Array) {
        if (!ecs.colliders.has(ev.entityA) || !ecs.colliders.has(ev.entityB)) continue;
        const CollisionBody &ca = ecs.colliders.get(ev.entityA);
        const CollisionBody &cb = ecs.colliders.get(ev.entityB);

        if (ca.colliderType == attacker && cb.colliderType == victim)
            callback(ev.entityA, ev.entityB, ev);
        else if (ca.colliderType == victim && cb.colliderType == attacker)
            callback(ev.entityB, ev.entityA, ev);
    }
}

// Gibt alle Kollisionen zwischen typeA und typeB zurück.
// pair.first = typeA-Entity, pair.second = typeB-Entity.
inline std::vector<std::pair<Entity, Entity>> getCollisions(
    const EcsDatenbank &ecs,
    ColliderType typeA,
    ColliderType typeB)
{
    std::vector<std::pair<Entity, Entity>> result;
    for (const CollisionEvent &ev : ecs.collisionEvents_Array) {
        if (!ecs.colliders.has(ev.entityA) || !ecs.colliders.has(ev.entityB)) continue;
        const CollisionBody &ca = ecs.colliders.get(ev.entityA);
        const CollisionBody &cb = ecs.colliders.get(ev.entityB);

        if (ca.colliderType == typeA && cb.colliderType == typeB)
            result.emplace_back(ev.entityA, ev.entityB);
        else if (ca.colliderType == typeB && cb.colliderType == typeA)
            result.emplace_back(ev.entityB, ev.entityA);
    }
    return result;
}

inline void collisionEvents(EcsDatenbank &ecs_data, float deltaTime) {
    auto colliders = ecs_data.colliders.entities();
    //Todo die richtigen Colliders benutzten, nur die in der simulate distante; nicht jedes mit jedes vergleichen sonder nur umliegende chunks

    ecs_data.collisionEvents_Array.clear();
    ecs_data.collisionPairSet.clear();
    ecs_data.collidingEntities.clear();

    for (size_t i = 0; i < colliders.size(); ++i) {
        Entity entityA = colliders[i];
        if (!ecs_data.colliders.has(entityA)) continue;
        for (size_t j = i + 1; j < colliders.size(); ++j) {
            Entity entityB = colliders[j];
            if (!ecs_data.colliders.has(entityB)) continue;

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
