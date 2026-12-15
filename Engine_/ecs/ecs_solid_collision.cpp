#include "ecs_solid_collision.h"

#include <resources/EcsComponents.h>
#include "ecs/CollisionTags.h"
#include "world/ChunkManager.h"

#include <algorithm>
#include <cmath>
#include <flecs.h>
#include <glm/glm.hpp>
#include <limits>

namespace {
    constexpr float kContactEpsilon = 1e-4f;
    constexpr float kMaxStepHeight = 1.0f;

    bool overlapsOnAxis(float minA, float maxA, float minB, float maxB) {
        return minA < maxB - kContactEpsilon && maxA > minB + kContactEpsilon;
    }

    bool hasTerrainClearance(ChunkManager& chunks, const Collider& collider,
                             const glm::vec3& position) {
        const glm::vec3 half = collider.size * 0.5f;
        const glm::vec3 entityMin = position + collider.offset - half;
        const glm::vec3 entityMax = position + collider.offset + half;
        const glm::vec3 blockMin = glm::floor(entityMin);
        const glm::vec3 blockMax = glm::ceil(entityMax);

        for (int bx = static_cast<int>(blockMin.x); bx <= static_cast<int>(blockMax.x); ++bx)
        for (int by = static_cast<int>(blockMin.y); by <= static_cast<int>(blockMax.y); ++by)
        for (int bz = static_cast<int>(blockMin.z); bz <= static_cast<int>(blockMax.z); ++bz) {
            if (chunks.getBlockWorld(bx, by, bz) == 0) continue;
            const uint8_t volume = chunks.getBlockVolumeWorld(bx, by, bz);
            for (int hy = 0; hy < 2; ++hy)
            for (int hz = 0; hz < 2; ++hz)
            for (int hx = 0; hx < 2; ++hx) {
                const unsigned bit = static_cast<unsigned>(hx + 2 * hz + 4 * hy);
                if ((volume & (1u << bit)) == 0) continue;
                const glm::vec3 subMin(bx + hx * 0.5f,
                                       by + hy * 0.5f,
                                       bz + hz * 0.5f);
                const glm::vec3 subMax = subMin + glm::vec3(0.5f);
                if (overlapsOnAxis(entityMin.x, entityMax.x, subMin.x, subMax.x) &&
                    overlapsOnAxis(entityMin.y, entityMax.y, subMin.y, subMax.y) &&
                    overlapsOnAxis(entityMin.z, entityMax.z, subMin.z, subMax.z))
                    return false;
            }
        }
        return true;
    }
}

using coll::ownerOf;

void ecs_solid_collision::onRegister(flecs::world &world) {
    // ── 1) Entity-Entity: solide Kontakte per inverser Masse trennen ──────────
    world.system("SolidResolution")
            .kind(flecs::OnUpdate)
            .with<Collider>()
            .with<coll::Type, coll::Solid>()
            .with<Collision>(flecs::Wildcard)
            .run([](flecs::iter &it) {
                while (it.next()) {
                    for (auto i: it) {
                        flecs::entity e = it.entity(i);

                        flecs::entity owner = ownerOf(e);
                        if (!owner.has<ecs::Rigidbody>()) continue;
                        auto& rb = owner.get_mut<ecs::Rigidbody>();
                        const float myInv = rb.invMass; // statisch (0) ⇒ bewegt sich nicht

                        e.each<Collision>([&](flecs::entity other) {
                            // Nur solide Gegenseiten stoßen ab (reine Hitbox-Kontakte
                            // sind für Schaden da, nicht fürs Verdrängen).
                            if (!other.has<coll::Type, coll::Solid>()) return;
                            if (!e.has<Collision>(other)) return;

                            const Collision& col = e.get<Collision>(other);

                            flecs::entity otherOwner = ownerOf(other);
                            const float otherInv = otherOwner.has<ecs::Rigidbody>()
                                                       ? otherOwner.get<ecs::Rigidbody>().invMass
                                                       : 0.0f;

                            const float sum = myInv + otherInv;
                            if (sum <= 0.0f) return;      // beide statisch
                            const float share = myInv / sum; // mein Anteil an der Trennung
                            if (share <= 0.0f) return;    // ich bin statisch

                            // col.penetration ist zu MEINER Bewegung zu addieren.
                            rb.movement += col.penetration * share;

                            if (col.normal.x != 0.0f) rb.velocity.x = 0.0f;
                            if (col.normal.z != 0.0f) rb.velocity.z = 0.0f;
                            if (col.normal.y != 0.0f) {
                                rb.velocity.y = 0.0f;
                                if (col.normal.y > 0.0f) rb.isGrounded = true;
                            }
                        });
                    }
                }
            });

    // ── 2) Terrain: solide Rigidbodies gegen die Voxel-Blöcke auflösen ────────
    ChunkManager* chunks = chunkManager_;
    if (!chunks) return; // ohne Terrain (reine WorldBase) entfällt das System

    world.system("TerrainResolution")
            .kind(flecs::OnUpdate)
            .with<Collider>()
            .with<coll::Type, coll::Solid>()
            .run([chunks](flecs::iter &it) {
                while (it.next()) {
                    for (auto i: it) {
                        flecs::entity e = it.entity(i);
                        flecs::entity owner = ownerOf(e);
                        if (!owner.has<ecs::Rigidbody>() || !owner.has<ecs::Transformation>()) continue;

                        auto& rb = owner.get_mut<ecs::Rigidbody>();
                        const Collider c = e.get<Collider>();
                        const glm::vec3 pos = owner.get<ecs::Transformation>().position;

                        // Erst vertikal, dann horizontal auflösen. Dadurch werden
                        // winzige Überlappungen am Boden nicht als seitliche
                        // Kollision an einer Blocknaht interpretiert.
                        const glm::vec3 requestedMovement = rb.movement;
                        glm::vec3 resolvedMovement(0.0f);
                        bool steppedThisTick = false;
                        constexpr int axisOrder[] = {1, 0, 2}; // Y, X, Z

                        auto beginStepIfPossible = [&](int bx, int by, int bz,
                                                       int hx, int hz,
                                                       int movementAxis,
                                                       const glm::vec3& basePosition) {
                            if (steppedThisTick || rb.stepActive || !rb.isGrounded ||
                                rb.velocity.y > 0.0f)
                                return false;

                            const uint8_t volume = chunks->getBlockVolumeWorld(bx, by, bz);
                            float highestOccupiedTop = -std::numeric_limits<float>::infinity();
                            for (int hy = 0; hy < 2; ++hy) {
                                const unsigned bit = static_cast<unsigned>(hx + 2 * hz + 4 * hy);
                                if (volume & (1u << bit))
                                    highestOccupiedTop = std::max(
                                        highestOccupiedTop, by + hy * 0.5f + 0.5f);
                            }
                            if (!std::isfinite(highestOccupiedTop)) return false;

                            const float feetY = basePosition.y + c.offset.y - c.size.y * 0.5f;
                            const float rise = highestOccupiedTop - feetY;
                            if (rise <= kContactEpsilon || rise > kMaxStepHeight + kContactEpsilon)
                                return false;

                            glm::vec3 candidatePosition = basePosition;
                            candidatePosition.y += rise;
                            if (movementAxis == 0) {
                                candidatePosition.x += requestedMovement.x;
                                candidatePosition.z += requestedMovement.z;
                            } else {
                                candidatePosition[movementAxis] +=
                                    requestedMovement[movementAxis];
                            }
                            if (!hasTerrainClearance(*chunks, c, candidatePosition))
                                return false;

                            // Gemeinsamer Step-up: horizontalen Weg und nötigen
                            // Höhengewinn im selben Tick anwenden. Die Zielposition
                            // wurde oben vollständig auf freie Colliderfläche geprüft.
                            resolvedMovement.y += rise;
                            rb.velocity.y = 0.0f;
                            rb.isGrounded = true;
                            rb.stepActive = false;
                            rb.stepTargetHeight = 0.0f;
                            rb.stepElapsed = 0.0f;
                            steppedThisTick = true;
                            return true;
                        };

                        for (const int axis : axisOrder) {
                            const float requestedAxisMovement = requestedMovement[axis];
                            if (steppedThisTick && axis != 1) {
                                resolvedMovement[axis] += requestedAxisMovement;
                                continue;
                            }
                            const glm::vec3 basePosition = pos + resolvedMovement;
                            const glm::vec3 half = c.size * 0.5f;
                            const glm::vec3 startMin = basePosition + c.offset - half;
                            const glm::vec3 startMax = basePosition + c.offset + half;
                            glm::vec3 sweptMin = startMin;
                            glm::vec3 sweptMax = startMax;
                            sweptMin[axis] += std::min(requestedAxisMovement, 0.0f);
                            sweptMax[axis] += std::max(requestedAxisMovement, 0.0f);

                            const glm::vec3 blockMin = glm::floor(sweptMin);
                            const glm::vec3 blockMax = glm::ceil(sweptMax);
                            float allowedMovement = requestedAxisMovement;

                            for (int bx = static_cast<int>(blockMin.x); bx <= static_cast<int>(blockMax.x); ++bx)
                            for (int by = static_cast<int>(blockMin.y); by <= static_cast<int>(blockMax.y); ++by)
                            for (int bz = static_cast<int>(blockMin.z); bz <= static_cast<int>(blockMax.z); ++bz) {
                                if (chunks->getBlockWorld(bx, by, bz) == 0) continue;

                                const uint8_t volume = chunks->getBlockVolumeWorld(bx, by, bz);
                                for (int hy = 0; hy < 2; ++hy)
                                for (int hz = 0; hz < 2; ++hz)
                                for (int hx = 0; hx < 2; ++hx) {
                                    const unsigned bit = static_cast<unsigned>(hx + 2 * hz + 4 * hy);
                                    if ((volume & (1u << bit)) == 0) continue;
                                    if (steppedThisTick) continue;

                                    const glm::vec3 subMin(
                                        bx + hx * 0.5f,
                                        by + hy * 0.5f,
                                        bz + hz * 0.5f);
                                    const glm::vec3 subMax = subMin + glm::vec3(0.5f);
                                    bool overlapsPerpendicularAxes = true;
                                    for (int otherAxis = 0; otherAxis < 3; ++otherAxis) {
                                        if (otherAxis == axis) continue;
                                        if (!overlapsOnAxis(startMin[otherAxis], startMax[otherAxis],
                                                            subMin[otherAxis], subMax[otherAxis])) {
                                            overlapsPerpendicularAxes = false;
                                            break;
                                        }
                                    }
                                    if (!overlapsPerpendicularAxes) continue;

                                    const float center = (startMin[axis] + startMax[axis]) * 0.5f;
                                    const float obstacleCenter = (subMin[axis] + subMax[axis]) * 0.5f;
                                    const bool overlapsOnMovementAxis =
                                        overlapsOnAxis(startMin[axis], startMax[axis],
                                                       subMin[axis], subMax[axis]);

                                    if (requestedAxisMovement > 0.0f) {
                                        if (overlapsOnMovementAxis && center < obstacleCenter) {
                                            if (axis != 1 && beginStepIfPossible(
                                                    bx, by, bz, hx, hz, axis, basePosition)) {
                                                allowedMovement = requestedAxisMovement;
                                                continue;
                                            }
                                            // Bereits leicht in eine Wand eingesunken:
                                            // an die Eintrittsfläche zurücksetzen.
                                            allowedMovement = std::min(
                                                allowedMovement, subMin[axis] - startMax[axis]);
                                        } else if (!overlapsOnMovementAxis &&
                                                   startMax[axis] <= subMin[axis] + kContactEpsilon &&
                                                   startMax[axis] + allowedMovement > subMin[axis] + kContactEpsilon) {
                                            if (axis != 1 && beginStepIfPossible(
                                                    bx, by, bz, hx, hz, axis, basePosition)) {
                                                allowedMovement = requestedAxisMovement;
                                                continue;
                                            }
                                            allowedMovement = std::min(
                                                allowedMovement, std::max(0.0f, subMin[axis] - startMax[axis]));
                                        }
                                    } else if (requestedAxisMovement < 0.0f) {
                                        if (overlapsOnMovementAxis && center > obstacleCenter) {
                                            if (axis != 1 && beginStepIfPossible(
                                                    bx, by, bz, hx, hz, axis, basePosition)) {
                                                allowedMovement = requestedAxisMovement;
                                                continue;
                                            }
                                            allowedMovement = std::max(
                                                allowedMovement, subMax[axis] - startMin[axis]);
                                        } else if (!overlapsOnMovementAxis &&
                                                   startMin[axis] >= subMax[axis] - kContactEpsilon &&
                                                   startMin[axis] + allowedMovement < subMax[axis] - kContactEpsilon) {
                                            if (axis != 1 && beginStepIfPossible(
                                                    bx, by, bz, hx, hz, axis, basePosition)) {
                                                allowedMovement = requestedAxisMovement;
                                                continue;
                                            }
                                            allowedMovement = std::max(
                                                allowedMovement, std::min(0.0f, subMax[axis] - startMin[axis]));
                                        }
                                    }
                                }
                            }

                            resolvedMovement[axis] += allowedMovement;
                            if (allowedMovement != requestedAxisMovement) {
                                rb.velocity[axis] = 0.0f;
                                if (axis == 1 && requestedAxisMovement > 0.0f && rb.stepActive) {
                                    // Eine Decke blockiert den Lift: abbrechen,
                                    // damit der Spieler nicht in die Decke schiebt.
                                    rb.stepActive = false;
                                    rb.stepTargetHeight = 0.0f;
                                    rb.stepElapsed = 0.0f;
                                }
                                if (axis == 1 && requestedAxisMovement < 0.0f)
                                    rb.isGrounded = true;
                            }
                        }

                        rb.movement = resolvedMovement;
                    }
                }
            });
}
