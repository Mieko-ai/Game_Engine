//
// Created by Konstantin on 15.12.2025.
//

#ifndef GAME_ENVIROMENT_PHYSIKS_H
#define GAME_ENVIROMENT_PHYSIKS_H
#include "ecs/Components.h"
#include "ecs/Ecs_Datenbank.h"


namespace esc {
    inline void onEnterSolid(Ecs_Datenbank &ecs_datenbank,Entity solidEntity, Entity hitboxEntity, glm::vec3 normal, float penetration) {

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

    inline void physiks(Ecs_Datenbank &ecs_data) {
        for (CollisionEvent &collisionEvent: ecs_data.events) {
            Entity entityA = collisionEvent.entityA;
            Entity entityB = collisionEvent.entityB;

            if (!ecs_data.colliders.has(entityA) || !ecs_data.colliders.has(entityB)) continue;

            const Collider &colliderA = ecs_data.colliders.get(entityA);
            const Collider &colliderB = ecs_data.colliders.get(entityB);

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

            onEnterSolid(ecs_data, solidEntity, hitboxEntity, localNormal, collisionEvent.penetration);
        }
    }
}
#endif //GAME_ENVIROMENT_PHYSIKS_H
