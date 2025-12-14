// PhysicsStep.h (leichtgewichtig, ohne eigene Klasse)
#pragma once

#include <glm/glm.hpp>
#include <algorithm>

#include "ecs/Components.h"

#include "ecs/Ecs_Datenbank.h"



namespace ecs {
/*
    inline glm::vec3 shapeHalfExtents(const ShapeKey &shape, const glm::vec3 &worldScale) {
        if (shape.type == ShapeKey::Type::Box) {
            return glm::abs(shape.params * worldScale);
        } else {
            // Sphere: radius = params.x
            float r = shape.params.x * std::max(std::max(worldScale.x, worldScale.y), worldScale.z);
            return glm::vec3(r);
        }
    }
*/
    inline void simulate(Ecs_Datenbank &world, float deltaTime) {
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
            //       rigidbody->velocity *= std::max(0.0f, 1.0f - rigidbody->linearDamping);
            transform->position += rigidbody->velocity * deltaTime;

            rigidbody->forceAccum = glm::vec3(0);
            /*
                        // Kollision Boden
                        if (Collider_key *collider = world.colliders.try_get(entityId, "4")) {
                            const glm::vec3 scale = transform->scale; // oder (trans ? trans->scale : glm::vec3(1))
                            const ShapeKey &shape = collider->shape;
                            const glm::vec3 halfExt = shapeHalfExtents(shape, scale);

                            const float bottom = (transform->position + collider->localOffset).y - halfExt.y;
                            if (false) {
                                //hier beningung für bouns

                                if (bottom < 0.0f) {
                                    transform->position.y -= bottom;
                                    if (rigidbody->velocity.y < 0.0f) {
                                        const float restitution = 0.25f; // bouns
                                        rigidbody->velocity.y = -rigidbody->velocity.y * restitution;
                                        rigidbody->velocity.x *= 0.9f;
                                        rigidbody->velocity.z *= 0.9f;
                                    }
                                }
                            } else {
                                if (bottom < 0.0f) {
                                    transform->position.y -= bottom;
                                    if (rigidbody->velocity.y < 0.0f) {
                                        rigidbody->velocity.y = 0.0f;
                                    }
                                }
                            }
                        }
                        */
        }
    }

    inline void resolveGroundCollision(glm::vec3 &entityPosition, glm::vec3 &entityVelocity, const Collider &collider
    ) {
        float deepestPenetration = 0.0f; // wie weit sind wir unter y=0?
        bool hasPenetration = false;

        // --- Boxes checken ---
        for (const Box &colliderBox: collider.boxes) {
            glm::vec3 boxCenterWorld = entityPosition + colliderBox.offset;
            glm::vec3 boxHalfExtents = colliderBox.length * 0.5f;

            float bottomY = boxCenterWorld.y - boxHalfExtents.y;
            float penetration = 0.0f - bottomY; // wie weit unter 0?

            if (penetration > 0.0f) {
                hasPenetration = true;
                deepestPenetration = std::max(deepestPenetration, penetration);
            }
        }

        // --- Spheres checken ---
        for (const Sphere &colliderSphere: collider.spheres) {
            glm::vec3 sphereCenterWorld = entityPosition + colliderSphere.offset;
            float bottomY = sphereCenterWorld.y - colliderSphere.radius;
            float penetration = 0.0f - bottomY;

            if (penetration > 0.0f) {
                hasPenetration = true;
                deepestPenetration = std::max(deepestPenetration, penetration);
            }
        }

        // Wenn irgendwas unter dem Boden ist → hochschieben + Velocity killen (nach unten)
        if (hasPenetration) {
            entityPosition.y += deepestPenetration;

            if (entityVelocity.y < 0.0f) {
                entityVelocity.y = 0.0f;
            }
        }
    }

    bool isColliderCollidingWithWorldAtPosition(glm::vec3 vec, const Collider &collider, const Ecs_Datenbank &world,
                                                Entity entity);

    inline void simulateGravity(Ecs_Datenbank &world, float deltaTime) {
        if (deltaTime <= 0.0f) return;
        const glm::vec3 gravity(0.0f, -150.0f, 0.0f);
        const float fallGravityMultiplier = 2.0f;
        // Snapshot NUR der Entity-IDs (klein, stabil)
        std::vector<Entity> entityHasData = world.rigidbodies.entities();
        // by value (Kopie der IDs)
        if (!entityHasData.size()) return;
        //std::cout << "hi: " << entityHasData.size() << std::endl;
        // Wichtig: Ab hier darf niemand ecsWorld.rigidbodies mutieren!
        for (Entity entityId: entityHasData) {
            // --- Früh validieren, aber nicht return/continue ---
            Rigidbody *rigidbody = world.rigidbodies.try_get(entityId, "19");
            if (!rigidbody) continue;
            if (!world.transforms.has(entityId)) continue;
            Transformation *transform = world.transforms.try_get(entityId, "3");
            if (!rigidbody->useGravity) continue;

            const float maxFallSpeed = -50.0f;
            //rigidbody->velocity.y = std::max(rigidbody->velocity.y, maxFallSpeed);
            if (rigidbody->velocity.y < 0.0f) {
                rigidbody->velocity.y += gravity.y * (fallGravityMultiplier - 1.0f) * deltaTime;
            } else {
                rigidbody->velocity += gravity * deltaTime;
            }

            transform->position += rigidbody->velocity * deltaTime;



        }
    }


    inline void collisionStep(Ecs_Datenbank &world, float deltaTime) {
        std::vector<Entity> entityHasCollider = world.colliders.entities(); // by value (Kopie der IDs)
        
    }

} // namespace ecs
