// PhysicsStep.h (leichtgewichtig, ohne eigene Klasse)
#pragma once

#include <glm/glm.hpp>
#include <algorithm>

#include "ecs/Components.h"

namespace ecs {
    inline glm::vec3 shapeHalfExtents(const ShapeKey &shape, const glm::vec3 &worldScale) {
        if (shape.type == ShapeKey::Type::Box) {
            return glm::abs(shape.params * worldScale);
        } else {
            // Sphere: radius = params.x
            float r = shape.params.x * std::max(std::max(worldScale.x, worldScale.y), worldScale.z);
            return glm::vec3(r);
        }
    }

    inline void simulate(World_Entities& world, float deltaTime) {
        if (deltaTime <= 0.0f) return;

        const glm::vec3 gravity(0.0f, -9.81f, 0.0f);

        // Snapshot NUR der Entity-IDs (klein, stabil)
        std::vector<Entity> entityHasData = world.rigidbodies.entities(); // by value (Kopie der IDs)
        if (!entityHasData.size()) return;
       // std::cout << "hi: " << entityHasData.size() << std::endl;

        // Wichtig: Ab hier darf niemand ecsWorld.rigidbodies mutieren!
        for (Entity entityId: entityHasData) {
            // --- Früh validieren, aber nicht return/continue ---
            Rigidbody *rigidbody = world.rigidbodies.try_get(entityId, "19");
            if (!rigidbody) continue;
            if (!world.transforms.has(entityId)) continue;
            Transformation *transform = world.transforms.try_get(entityId, "3");
            if (rigidbody->invMass == 0.0f) {
                rigidbody->forceAccum = glm::vec3(0);
                continue;
            }


            // Kräfte
            if (rigidbody->useGravity) rigidbody->forceAccum += gravity * rigidbody->mass;

            // Integration
            const glm::vec3 acceleration = rigidbody->forceAccum * rigidbody->invMass;
            rigidbody->velocity += acceleration * deltaTime;
            rigidbody->velocity *= std::max(0.0f, 1.0f - rigidbody->linearDamping);
            transform->position += rigidbody->velocity * deltaTime;

            rigidbody->forceAccum = glm::vec3(0);

            // Kollision Boden
            if (Collider *collider = world.colliders.try_get(entityId, "4")) {
                const glm::vec3 scale = transform->scale; // oder (trans ? trans->scale : glm::vec3(1))
                const ShapeKey &shape = collider->shape;
                const glm::vec3 halfExt = shapeHalfExtents(shape, scale);

                const float bottom = (transform->position + collider->localOffset).y - halfExt.y;
                if (false) {//hier beningung für bouns

                if (bottom < 0.0f) {
                    transform->position.y -= bottom;
                    if (rigidbody->velocity.y < 0.0f) {
                        const float restitution = 0.25f;    // bouns
                        rigidbody->velocity.y = -rigidbody->velocity.y * restitution;
                        rigidbody->velocity.x *= 0.9f;
                        rigidbody->velocity.z *= 0.9f;
                    }
                }

                }else {

                if (bottom < 0.0f) {
                    transform->position.y -= bottom;
                    if (rigidbody->velocity.y < 0.0f) {
                        rigidbody->velocity.y = 0.0f;
                    }
                }
                }
            }
        }
    }
} // namespace ecs
