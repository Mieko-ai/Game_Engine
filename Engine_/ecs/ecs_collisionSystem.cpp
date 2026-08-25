//
// Created by Konstantin on 03.08.2026.
//

#include "ecs_collisionSystem.h"

#include <resources/EcsComponents.h>
#include "ecs/CollisionTags.h"

#include <algorithm>
#include <limits>
#include <vector>

namespace {
    using coll::ownerOf;

    glm::vec3 movementOf(flecs::entity owner) {
        return owner.has<ecs::Rigidbody>() ? owner.get<ecs::Rigidbody>().movement : glm::vec3(0.0f);
    }
}

void ecs_collisionSystem::onRegister(flecs::world &world) {
    world.system("CollisionDetection")
            .kind(flecs::OnUpdate)
            .with<Collider>()
            .run([](flecs::iter &it) {
                // 1. Alle Collider-Entities einsammeln und die Kollisionen des
                //    Vorframes löschen (sonst schieben veraltete Kontakte weiter).
                std::vector<flecs::entity> colliders;
                while (it.next()) {
                    for (auto i: it) {
                        flecs::entity e = it.entity(i);
                        e.remove<Collision>(flecs::Wildcard);
                        colliders.push_back(e);
                    }
                }

                // 2. Entity-Entity (O(n²) — die Entity-Zahl ist klein; eine
                //    Chunk-Broadphase kann später wieder davor). Symmetrisch
                //    schreiben; die Massen-Aufteilung passiert in der Auflösung.
                for (size_t i = 0; i < colliders.size(); ++i) {
                    flecs::entity ea = colliders[i];
                    flecs::entity oa = ownerOf(ea);
                    if (!oa.has<ecs::Transformation>()) continue;
                    const Collider ca = ea.get<Collider>();
                    glm::vec3 posA = oa.get<ecs::Transformation>().position;
                    glm::vec3 movA = movementOf(oa);

                    for (size_t j = i + 1; j < colliders.size(); ++j) {
                        flecs::entity eb = colliders[j];
                        flecs::entity ob = ownerOf(eb);
                        if (ob == oa) continue; // zwei Collider desselben Objekts nicht gegeneinander
                        if (!ob.has<ecs::Transformation>()) continue;

                        const Collider cb = eb.get<Collider>();
                        glm::vec3 posB = ob.get<ecs::Transformation>().position;
                        glm::vec3 movB = movementOf(ob);

                        Collision col = getCollision(posA, movA, ca, posB, movB, cb);
                        if (glm::length(col.penetration) <= 0.0f) continue;

                        ea.set<Collision>(eb, col);
                        Collision inv;
                        inv.penetration = -col.penetration;
                        inv.normal      = -col.normal;
                        eb.set<Collision>(ea, inv);
                    }
                }
            });
}

Collision ecs_collisionSystem::getCollision(glm::vec3 positionA, glm::vec3 movementA, const Collider& colliderA,
                                            glm::vec3 positionB, glm::vec3 movementB, const Collider& colliderB) {
    Collision result{}; // penetration = (0,0,0) => keine Kollision

    // --- Layer/Mask Check ---
    bool canCollide = (colliderA.mask & colliderB.layer) && (colliderB.mask & colliderA.layer);
    if (!canCollide) return result;

    const glm::vec3 aHalf = colliderA.size * 0.5f;
    const glm::vec3 bHalf = colliderB.size * 0.5f;
    const glm::vec3 aCenter = positionA + colliderA.offset;
    const glm::vec3 bCenter = positionB + colliderB.offset;

    const glm::vec3 combinedHalf = aHalf + bHalf;
    const glm::vec3 delta0 = aCenter - bCenter; // Trennung JETZT (t=0)
    const glm::vec3 overlap0 = combinedHalf - glm::abs(delta0);

    // --- Fall 1: bereits überlappend (Ruhekontakt / eingesunken) → MTV auf der
    //     Achse mit kleinster Überlappung herausschieben. ---
    if (overlap0.x > 0.0f && overlap0.y > 0.0f && overlap0.z > 0.0f) {
        glm::vec3 normal(0.0f), penetration(0.0f);
        if (overlap0.x < overlap0.y && overlap0.x < overlap0.z) {
            normal.x = delta0.x < 0.0f ? -1.0f : 1.0f;
            penetration.x = overlap0.x * normal.x;
        } else if (overlap0.y < overlap0.z) {
            normal.y = delta0.y < 0.0f ? -1.0f : 1.0f;
            penetration.y = overlap0.y * normal.y;
        } else {
            normal.z = delta0.z < 0.0f ? -1.0f : 1.0f;
            penetration.z = overlap0.z * normal.z;
        }
        result.penetration = penetration;
        result.normal      = normal;
        return result;
    }

    // --- Fall 2: Swept-AABB — A bewegt sich relativ zu B in diese Bewegung hinein.
    //     Die Auflösung stoppt A an der Kontaktfläche (kein Durchtunneln bei hohem
    //     Tempo, keine falsche MTV-Achse aus der End-Überlappung). ---
    const glm::vec3 relVelocity = movementA - movementB;

    glm::vec3 entryTime(0.0f), exitTime(0.0f);
    for (int i = 0; i < 3; i++) {
        const float d  = delta0[i];
        const float ch = combinedHalf[i];
        if (relVelocity[i] > 0.0f) {
            entryTime[i] = (-ch - d) / relVelocity[i];
            exitTime[i]  = ( ch - d) / relVelocity[i];
        } else if (relVelocity[i] < 0.0f) {
            entryTime[i] = ( ch - d) / relVelocity[i];
            exitTime[i]  = (-ch - d) / relVelocity[i];
        } else {
            const bool overlapping = std::abs(d) < ch;
            entryTime[i] = overlapping ? -std::numeric_limits<float>::infinity()
                                       :  std::numeric_limits<float>::infinity();
            exitTime[i]  = std::numeric_limits<float>::infinity();
        }
    }

    const float finalEntry = std::max({entryTime.x, entryTime.y, entryTime.z});
    const float finalExit  = std::min({exitTime.x, exitTime.y, exitTime.z});

    // Kein Kontakt im Bewegungsfenster [0,1] (oder sie entfernen sich).
    if (finalEntry > finalExit || finalEntry < 0.0f || finalEntry > 1.0f || finalExit < 0.0f)
        return result;

    // Eintrittsachse = die Achse, die den Kontakt zuletzt herstellt (max entryTime).
    int axis = 0;
    if (entryTime.y > entryTime[axis]) axis = 1;
    if (entryTime.z > entryTime[axis]) axis = 2;

    glm::vec3 normal(0.0f), penetration(0.0f);
    normal[axis] = relVelocity[axis] < 0.0f ? 1.0f : -1.0f; // Fläche zeigt A entgegen
    // Restbewegung entlang der Achse zurücknehmen, damit A genau am Kontakt stoppt:
    penetration[axis] = -(1.0f - finalEntry) * relVelocity[axis];

    result.penetration = penetration;
    result.normal      = normal;
    return result;
}
