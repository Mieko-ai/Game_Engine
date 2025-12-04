#pragma once

#include <string>
#include <vector>
#include <algorithm>
#include <glm/vec3.hpp>
#include <glm/glm.hpp>

#include "ecs/Ecs_Datenbank.h"
#include "ecs/Ecs_Datenbank.h"   // oder wie dein ECS-Header wirklich heißt


// ------------------------------------------------------------
// Collider-Strukturen
// ------------------------------------------------------------
struct Sphere {
    float radius = 0.0f;
    glm::vec3 offset = glm::vec3(0.0f);
};

struct Box {
    glm::vec3 length = glm::vec3(0.0f); // volle Größe (width, height, depth)
    glm::vec3 offset = glm::vec3(0.0f);
};

struct Collider {
    std::vector<Box> boxes;
    std::vector<Sphere> spheres;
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
        const glm::vec3 &positionA, const Collider &colliderA,
        const glm::vec3 &positionB, const Collider &colliderB
    ) {
        // A: Boxen gegen B: Boxen + Spheres
        for (const Box &boxA: colliderA.boxes) {
            for (const Box &boxB: colliderB.boxes) {
                if (boxCollidesBox(positionA, boxA, positionB, boxB)) {
                    return true;
                }
            }

            for (const Sphere &sphereB: colliderB.spheres) {
                if (sphereCollidesBox(positionB, sphereB, positionA, boxA)) {
                    return true;
                }
            }
        }

        // A: Spheres gegen B: Boxen + Spheres
        for (const Sphere &sphereA: colliderA.spheres) {
            for (const Box &boxB: colliderB.boxes) {
                if (sphereCollidesBox(positionA, sphereA, positionB, boxB)) {
                    return true;
                }
            }

            for (const Sphere &sphereB: colliderB.spheres) {
                if (sphereCollidesSphere(positionA, sphereA, positionB, sphereB)) {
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
    static bool boxCollidesBox(
        const glm::vec3 &worldPosA, const Box &boxA,
        const glm::vec3 &worldPosB, const Box &boxB
    ) {
        glm::vec3 aCenter = worldPosA + boxA.offset;
        glm::vec3 bCenter = worldPosB + boxB.offset;

        glm::vec3 aHalf = boxA.length * 0.5f;
        glm::vec3 bHalf = boxB.length * 0.5f;

        glm::vec3 distance = glm::abs(aCenter - bCenter);

        return (distance.x <= (aHalf.x + bHalf.x)) &&
               (distance.y <= (aHalf.y + bHalf.y)) &&
               (distance.z <= (aHalf.z + bHalf.z));
    }

    // --------------------------------------------------------
    // Sphere vs Sphere
    // --------------------------------------------------------
    static bool sphereCollidesSphere(
        const glm::vec3 &worldPosA, const Sphere &sphereA,
        const glm::vec3 &worldPosB, const Sphere &sphereB
    ) {
        glm::vec3 aCenter = worldPosA + sphereA.offset;
        glm::vec3 bCenter = worldPosB + sphereB.offset;

        glm::vec3 delta = aCenter - bCenter;
        float distanceSquared = glm::dot(delta, delta);

        float combinedRadius = sphereA.radius + sphereB.radius;
        float combinedRadiusSquared = combinedRadius * combinedRadius;

        return distanceSquared <= combinedRadiusSquared;
    }

    // --------------------------------------------------------
    // Sphere vs Box (3D)
    // --------------------------------------------------------
    static bool sphereCollidesBox(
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

        return distanceSquared <= (sphere.radius * sphere.radius);
    }

    static float clampFloat(float value, float minVal, float maxVal) {
        return std::max(minVal, std::min(value, maxVal));
    }
};
