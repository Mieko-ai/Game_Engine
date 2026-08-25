//
// Created by Konstantin on 03.08.2026.
//

#ifndef GAME_ENGINE_ECS_COLLISIONSYSTEM_H
#define GAME_ENGINE_ECS_COLLISIONSYSTEM_H

#include "core/ME_Plugin.h"
#include <resources/EcsComponents.h>

// Reine Kollisionserkennung (Swept-AABB) für Entity-Entity-Kontakte: schreibt pro
// Kontakt ein (Collision, other)-Pair auf beide Collider-Entities. KEINE Bewegung/
// Auflösung hier — das macht ecs_solid_collision (Entity-Paare + Terrain).
class ecs_collisionSystem : public ME_Plugin {
public:
    void onRegister(flecs::world &world) override;

    // Swept-AABB von A gegen B. penetration ist die Korrektur, die zu A.movement
    // ADDIERT A gerade an die Kontaktfläche bringt (bzw. bei bestehender Überlappung
    // der MTV, der A aus B schiebt). normal = Kontaktnormale auf A. Nullvektor =
    // keine Kollision (auch bei Layer/Mask-Miss). Statisch genutzt auch von der
    // Terrain-Auflösung in ecs_solid_collision.
    static Collision getCollision(glm::vec3 positionA, glm::vec3 movementA, const Collider& colliderA,
                                  glm::vec3 positionB, glm::vec3 movementB, const Collider& colliderB);
};


#endif //GAME_ENGINE_ECS_COLLISIONSYSTEM_H
