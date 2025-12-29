#pragma once

#include <string>
#include <vector>
#include <algorithm>
#include <glm/vec3.hpp>
#include <glm/glm.hpp>

#include "ecs/EcsComponents.h"
#include "ecs/EcsDatenbank.h"

// ------------------------------------------------------------
// Collider-Strukturen
// ------------------------------------------------------------



struct CollisionManifold {
    bool colliding;
    glm::vec3 normal;
    float penetration;
};

// ------------------------------------------------------------
// ColliderLogic: zentrale Kollisions-Helfer
// ------------------------------------------------------------
class ColliderLogic {
public:
    // --------------------------------------------------------
    // Prüft, ob zwei Collider an gegebenen Weltpositionen kollidieren
    // --------------------------------------------------------
    static bool checkCollision(
        Entity entityAA,
        Entity entityBB,
        ecs::EcsDatenbank &world,
        CollisionEvent &event
    ) {
        glm::vec3 positionA = world.transforms.get(entityAA).position;
        ecs::CollisionDetector colliderA = world.colliders.get(entityAA);
        glm::vec3 positionB = world.transforms.get(entityBB).position;
        ecs::CollisionDetector colliderB = world.colliders.get(entityBB);
        // A: Boxen gegen B: Boxen + Spheres
        for (const Box &boxA: colliderA.boxes) {
            for (const Box &boxB: colliderB.boxes) {
                CollisionManifold result = boxCollidesBox(positionA, boxA, positionB, boxB);
                if (result.colliding) {
                    event.entityA = entityAA;
                    event.entityB = entityBB;
                    event.normal = result.normal;
                    event.penetration = result.penetration;
                    return true;
                }
            }

            for (const Sphere &sphereB: colliderB.spheres) {
                CollisionManifold result = sphereCollidesBox(positionB, sphereB, positionA, boxA);
                if (result.colliding) {
                    event.entityA = entityAA;
                    event.entityB = entityBB;
                    event.normal = result.normal;
                    event.penetration = result.penetration;
                    return true;
                }
            }
        }

        // A: Spheres gegen B: Boxen + Spheres
        for (const Sphere &sphereA: colliderA.spheres) {
            for (const Box &boxB: colliderB.boxes) {
                CollisionManifold result = sphereCollidesBox(positionA, sphereA, positionB, boxB);
                if (result.colliding) {
                    event.entityA = entityAA;
                    event.entityB = entityBB;
                    event.normal = result.normal;
                    event.penetration = result.penetration;
                    return true; // man geht davon aus, dass nur eine box sich überlapt
                }
            }

            for (const Sphere &sphereB: colliderB.spheres) {
                CollisionManifold result = sphereCollidesSphere(positionA, sphereA, positionB, sphereB);
                if (result.colliding) {
                    event.entityA = entityAA;
                    event.entityB = entityBB;
                    event.normal = result.normal;
                    event.penetration = result.penetration;
                    return true;
                }
            }
        }

        return false;
    }

    // --------------------------------------------------------
    // Prüft, ob der Collider eines Entities an testPosition
    // mit irgendeinem anderen Collider in der Welt kollidiert.
    //
    // -> genau deine isPlayerCollidingAtPosition-Funktion,
    //    nur verallgemeinert und in ColliderLogic integriert.
    // --------------------------------------------------------


private:
    // --------------------------------------------------------
    // AABB vs AABB
    // --------------------------------------------------------
    static CollisionManifold boxCollidesBox(
        const glm::vec3 &worldPosA, const Box &boxA,
        const glm::vec3 &worldPosB, const Box &boxB
    ) {
        glm::vec3 aCenter = worldPosA + boxA.offset;
        glm::vec3 bCenter = worldPosB + boxB.offset;

        glm::vec3 aHalf = boxA.length * 0.5f;
        glm::vec3 bHalf = boxB.length * 0.5f;

        glm::vec3 distance = glm::abs(aCenter - bCenter);

        //Normal und penetration berechnen
        glm::vec3 delta = aCenter - bCenter;

        float overlapX = (aHalf.x + bHalf.x) - std::abs(delta.x);
        float overlapY = (aHalf.y + bHalf.y) - std::abs(delta.y);
        float overlapZ = (aHalf.z + bHalf.z) - std::abs(delta.z);
        //kleinste überlappung:

        glm::vec3 normal;
        float penetration;

        if (overlapX < overlapY && overlapX < overlapZ) {
            normal = (delta.x < 0) ? glm::vec3(-1, 0, 0) : glm::vec3(1, 0, 0);
            penetration = overlapX;
        } else if (overlapY < overlapZ) {
            normal = (delta.y < 0) ? glm::vec3(0, -1, 0) : glm::vec3(0, 1, 0);
            penetration = overlapY;
        } else {
            normal = (delta.z < 0) ? glm::vec3(0, 0, -1) : glm::vec3(0, 0, 1);
            penetration = overlapZ;
        }

        CollisionManifold result{};
        if (!((distance.x <= (aHalf.x + bHalf.x)) &&
              (distance.y <= (aHalf.y + bHalf.y)) &&
              (distance.z <= (aHalf.z + bHalf.z))))
            return result;

        result.colliding = true;
        result.normal = normal;
        result.penetration = penetration;
        return result;
    }

    // --------------------------------------------------------
    // Sphere vs Sphere
    // --------------------------------------------------------
    static CollisionManifold sphereCollidesSphere(
        const glm::vec3 &worldPosA, const Sphere &sphereA,
        const glm::vec3 &worldPosB, const Sphere &sphereB
    ) {
        glm::vec3 aCenter = worldPosA + sphereA.offset;
        glm::vec3 bCenter = worldPosB + sphereB.offset;

        glm::vec3 delta = aCenter - bCenter;
        float distanceSquared = glm::dot(delta, delta);

        float combinedRadius = sphereA.radius + sphereB.radius;
        float combinedRadiusSquared = combinedRadius * combinedRadius;


        glm::vec3 normal = glm::normalize(delta);
        float distance = glm::length(delta);
        float penetration = (sphereA.radius + sphereB.radius) - distance;

        if (distance == 0.0f) {
            normal = glm::vec3(0, 1, 0); // Fallback
        }


        CollisionManifold result{};
        if (!(distanceSquared <= combinedRadiusSquared)) return result;

        result.colliding = true;
        result.normal = normal;
        result.penetration = penetration;
        return result;
    }

    // --------------------------------------------------------
    // Sphere vs Box (3D)
    // --------------------------------------------------------
    static CollisionManifold sphereCollidesBox(
        const glm::vec3 &worldPosSphere, const Sphere &sphere,
        const glm::vec3 &worldPosBox, const Box &box
    ) {
        glm::vec3 sphereCenter = worldPosSphere + sphere.offset;
        glm::vec3 boxCenter = worldPosBox + box.offset;

        glm::vec3 half = box.length * 0.5f;

        glm::vec3 closestPoint;
        closestPoint.x = clampFloat(sphereCenter.x, boxCenter.x - half.x, boxCenter.x + half.x);
        closestPoint.y = clampFloat(sphereCenter.y, boxCenter.y - half.y, boxCenter.y + half.y);
        closestPoint.z = clampFloat(sphereCenter.z, boxCenter.z - half.z, boxCenter.z + half.z);

        glm::vec3 delta = sphereCenter - closestPoint;
        float distanceSquared = glm::dot(delta, delta);


        float distance = glm::length(delta);

        glm::vec3 normal;
        if (distance > 0.0f) {
            normal = delta / distance;
        } else {
            // Sphere-Zentrum liegt im Box-Zentrum → Fallback
            normal = glm::vec3(0, 1, 0);
        }
        float penetration = sphere.radius - distance;


        CollisionManifold result{};
        if (!(distanceSquared <= (sphere.radius * sphere.radius))) return result;

        result.colliding = true;
        result.normal = normal;
        result.penetration = penetration;
        return result;
    }

    static float clampFloat(float value, float minVal, float maxVal) {
        return std::max(minVal, std::min(value, maxVal));
    }
};
