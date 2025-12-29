//
// Created by Konstantin on 15.12.2025.
//

#ifndef GAME_ENVIROMENT_PHYSIKS_H
#define GAME_ENVIROMENT_PHYSIKS_H
#include "ecs/EcsComponents.h"
#include "ecs/EcsDatenbank.h"


const glm::vec3 gravity(0.0f, -150.0f, 0.0f);
const float fallGravityMultiplier = 2.0f;
const float maxFallSpeed = -50.0f;

    void addGravityToEntity(EcsDatenbank &world, float deltaTime, Entity entityId) {
        // --- Früh validieren, aber nicht return/continue ---
        Rigidbody *rigidbody = world.rigidbodies.try_get(entityId, "19");
        if (!rigidbody) return;;
        if (!world.transforms.has(entityId)) return;;
        Transformation *transform = world.transforms.try_get(entityId, "3");
        if (!rigidbody->useGravity) return;;

        //rigidbody->velocity.y = std::max(rigidbody->velocity.y, maxFallSpeed);
        if (rigidbody->velocity.y < 0.0f) {
            rigidbody->velocity.y += gravity.y * (fallGravityMultiplier - 1.0f) * deltaTime;
        } else {
            rigidbody->velocity += gravity * deltaTime;
        }

        transform->position += rigidbody->velocity * deltaTime;
    }

    inline void simulateGravity(EcsDatenbank &world, float deltaTime) {
        if (deltaTime <= 0.0f) return;
        // Snapshot NUR der Entity-IDs (klein, stabil)
        std::vector<Entity> entityHasData = world.rigidbodies.entities();
        // by value (Kopie der IDs)
        if (!entityHasData.size()) return;
        //std::cout << "hi: " << entityHasData.size() << std::endl;
        // Wichtig: Ab hier darf niemand ecsWorld.rigidbodies mutieren!
        for (Entity entityId: entityHasData) {
            addGravityToEntity(world, deltaTime, entityId);
        }
    }


    inline void onEnterSolidPushEntityOut(EcsDatenbank &ecs_datenbank,Entity solidEntity, Entity hitboxEntity, glm::vec3 normal, float penetration) {

        // Korrigiere das BEWEGTE (Hitbox-)Entity, nicht das Solid
        if (!ecs_datenbank.transforms.has(hitboxEntity)) return;
        auto &transform = ecs_datenbank.transforms.get(hitboxEntity);

        // Rigidbody optional behandeln (Hitbox kann sich bewegen, Solid oft nicht)
        if (ecs_datenbank.rigidbodies.has(hitboxEntity)) {
            auto &rigidbody = ecs_datenbank.rigidbodies.get(hitboxEntity);

            // Position rausdrücken (Normale zeigt von Solid -> Hitbox)
            const float slop = 0.001f;
            const float percent = 1.0f; // ggf. 0.8f zur Jitter-Reduktion
            float correction = std::max(penetration - slop, 0.0f) * percent;
            transform.position += normal * correction;

            // Geschwindigkeit in Normalenrichtung stoppen, nur wenn hineinbewegt
            float velocityAlongNormal = glm::dot(rigidbody.velocity, normal);
            if (velocityAlongNormal < 0.0f) {
                rigidbody.velocity -= velocityAlongNormal * normal;
            }

            // Auf den Boden prüfen (Normale zeigt nach oben)
            if (normal.y > 0.5f) { // grob nach oben
                rigidbody.isGrounded = true;
            }
        } else {
            // Falls kein Rigidbody: zumindest rausdrücken
            const float slop = 0.001f;
            const float percent = 1.0f;
            float correction = std::max(penetration - slop, 0.0f) * percent;
            transform.position += normal * correction;
        }
    }

    inline void wallCollision(EcsDatenbank &ecs_data) {
        for (CollisionEvent &collisionEvent: ecs_data.CollisionEvents_Array) {
            Entity entityA = collisionEvent.entityA;
            Entity entityB = collisionEvent.entityB;

            if (!ecs_data.colliders.has(entityA) || !ecs_data.colliders.has(entityB)) continue;

            const CollisionDetector &colliderA = ecs_data.colliders.get(entityA);
            const CollisionDetector &colliderB = ecs_data.colliders.get(entityB);

            Entity solidEntity;
            Entity hitboxEntity;
            glm::vec3 localNormal = collisionEvent.normal; // nicht das Event mutieren!

            if (colliderA.colliderType == ColliderType::Solid && colliderB.colliderType == ColliderType::Hitbox) {
                solidEntity = entityA;
                hitboxEntity = entityB;
                // Normale soll von Solid -> Hitbox zeigen.
                // Wenn die Kollisionsberechnung eine Normale von Hitbox -> Solid liefert, invertieren:
                localNormal = -localNormal;
            } else if (colliderA.colliderType == ColliderType::Hitbox && colliderB.colliderType == ColliderType::Solid) {
                solidEntity = entityB;
                hitboxEntity = entityA;
                // Hier zeigt localNormal bereits (Solid -> Hitbox) falls die Berechnung (A->B) war.
                // Bei Bedarf ggf. prüfen und invertieren.
            } else continue; // falsche Kombination

            onEnterSolidPushEntityOut(ecs_data, solidEntity, hitboxEntity, localNormal, collisionEvent.penetration);
        }
    }

#endif //GAME_ENVIROMENT_PHYSIKS_H
