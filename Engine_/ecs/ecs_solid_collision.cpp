#include "ecs_solid_collision.h"
#include "ecs_collisionSystem.h" // getCollision (Swept-AABB)

#include <resources/EcsComponents.h>
#include "ecs/CollisionTags.h"
#include "world/ChunkManager.h"

#include <flecs.h>
#include <glm/glm.hpp>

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

                        Collider blockCollider;
                        blockCollider.size   = glm::vec3(1.0f);
                        blockCollider.offset = glm::vec3(0.5f); // Blockmittelpunkt
                        blockCollider.layer  = LAYER_WALL;
                        blockCollider.mask   = static_cast<CollisionLayers>(LAYER_PLAYER | LAYER_ENTITY);

                        // AABB der geswepten Bewegung abtasten.
                        glm::vec3 mn = glm::floor(pos + c.offset - c.size * 0.5f + glm::min(rb.movement, glm::vec3(0.0f)));
                        glm::vec3 mx = glm::ceil (pos + c.offset + c.size * 0.5f + glm::max(rb.movement, glm::vec3(0.0f)));

                        for (int bx = static_cast<int>(mn.x); bx <= static_cast<int>(mx.x); ++bx)
                        for (int by = static_cast<int>(mn.y); by <= static_cast<int>(mx.y); ++by)
                        for (int bz = static_cast<int>(mn.z); bz <= static_cast<int>(mx.z); ++bz) {
                            if (chunks->getBlockWorld(bx, by, bz) == 0) continue; // Luft/ungeladen

                            glm::vec3 blockPos(bx, by, bz);
                            Collision col = ecs_collisionSystem::getCollision(
                                pos, rb.movement, c, blockPos, glm::vec3(0.0f), blockCollider);
                            if (glm::length(col.penetration) <= 0.0f) continue;

                            rb.movement += col.penetration; // A an die Blockfläche stoppen/schieben
                            if (col.normal.x != 0.0f) rb.velocity.x = 0.0f;
                            if (col.normal.z != 0.0f) rb.velocity.z = 0.0f;
                            if (col.normal.y != 0.0f) {
                                rb.velocity.y = 0.0f;
                                if (col.normal.y > 0.0f) rb.isGrounded = true; // steht auf dem Block
                            }
                        }
                    }
                }
            });
}
