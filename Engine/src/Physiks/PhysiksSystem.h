//
// PhysiksSystem.h
//

#ifndef GAME_ENVIROMENT_PHYSIKS_H
#define GAME_ENVIROMENT_PHYSIKS_H

#include "ecs/EcsComponents.h"
#include "ecs/EcsDatenbank.h"
#include <algorithm>

#ifndef PHYSICS_CONSTANTS_DEFINED
#define PHYSICS_CONSTANTS_DEFINED
static const glm::vec3 GRAVITY_VEC(0.0f, -60.0f, 0.0f);
static const float FALL_GRAVITY_MULTIPLIER = 2.0f; // Schnelleres Fallen als Steigen
static const float MAX_FALL_SPEED          = -600.0f; // Begrenzt maximale Fallgeschwindigkeit (CCD-Sicherheit)
//player variables
static const float JUMP_FORCE = 20.0f;
static const float PLAYER_SPEED = 7.0f;
static const int PLAYER_SPRINT_MULTIPLICATION = 2;
#endif

// ─────────────────────────────────────────────────────────────
//  CCD: Sweep-Test nach unten
//  Berechnet die maximale sichere Y-Bewegung beim Fallen,
//  um Tunneling durch Solid-Kollider zu verhindern.
// ─────────────────────────────────────────────────────────────
static float sweepDownward(EcsDatenbank &world, Entity entityId, float moveDeltaY) {
    if (moveDeltaY >= 0.0f) return moveDeltaY;
    if (!world.colliders.has(entityId)) return moveDeltaY;

    const CollisionBody &myCollider = world.colliders.get(entityId);
    if (myCollider.boxes.empty()) return moveDeltaY;

    const Box &myBox = myCollider.boxes[0];
    const Transformation &myTr = world.transforms.get(entityId);

    float myHalfX  = myBox.length.x * 0.5f;
    float myBottom = myTr.position.y + myBox.offset.y - myBox.length.y * 0.5f;
    float myCenterX = myTr.position.x + myBox.offset.x;

    float safeDelta = moveDeltaY; // negativer Wert: maximaler (betragsmäßig kleinster) sicherer Schritt

    for (Entity solidId : world.colliders.entities()) {
        if (solidId == entityId) continue;
        if (!world.colliders.has(solidId)) continue;

        const CollisionBody &solid = world.colliders.get(solidId);
        if (solid.colliderType != ColliderType::Solid) continue;

        // Layer/Mask Kompatibilität prüfen
        bool compatible = (myCollider.mask & solid.layer) != 0 && (solid.mask & myCollider.layer) != 0;
        if (!compatible) continue;

        if (!world.transforms.has(solidId)) continue;
        const Transformation &solidTr = world.transforms.get(solidId);

        for (const Box &solidBox : solid.boxes) {
            float solidHalfX = solidBox.length.x * 0.5f;
            float solidCenterX = solidTr.position.x + solidBox.offset.x;
            float solidTop = solidTr.position.y + solidBox.offset.y + solidBox.length.y * 0.5f;

            // Kein horizontales Overlap → Solid ist seitlich weg
            if (std::abs(myCenterX - solidCenterX) >= myHalfX + solidHalfX) continue;

            // Solid muss unterhalb des Spieler-Bodens liegen (noch nicht eingetaucht)
            if (solidTop > myBottom) continue;

            // Würde die Bewegung den Solid-Top unterschreiten? → Begrenzen
            if (myBottom + moveDeltaY < solidTop) {
                float limitedDelta = solidTop - myBottom; // exakt auf Solid-Oberkante setzen (≤ 0)
                safeDelta = std::max(safeDelta, limitedDelta);
            }
        }
    }

    return safeDelta;
}

// ─────────────────────────────────────────────────────────────
//  CCD: Sweep-Test horizontal
// ─────────────────────────────────────────────────────────────
static float sweepHorizontal(EcsDatenbank &world, Entity entityId, float moveDeltaX) {
    if (moveDeltaX == 0.0f) return moveDeltaX;
    if (!world.colliders.has(entityId)) return moveDeltaX;

    const CollisionBody &myCollider = world.colliders.get(entityId);
    if (myCollider.boxes.empty()) return moveDeltaX;

    const Box &myBox    = myCollider.boxes[0];
    const Transformation &myTr = world.transforms.get(entityId);

    float myHalfY   = myBox.length.y * 0.5f;
    float myCenterY = myTr.position.y + myBox.offset.y;
    float myCenterX = myTr.position.x + myBox.offset.x;
    float myEdge    = moveDeltaX > 0.0f
        ? myCenterX + myBox.length.x * 0.5f
        : myCenterX - myBox.length.x * 0.5f;

    float safeDelta = moveDeltaX;
    // Boden-Tiles mit minimaler Überschneidung (skin depth) nicht als Wand werten
    constexpr float verticalSkin = 0.05f;

    for (Entity solidId : world.colliders.entities()) {
        if (solidId == entityId) continue;
        if (!world.colliders.has(solidId)) continue;
        const CollisionBody &solid = world.colliders.get(solidId);
        if (solid.colliderType != ColliderType::Solid) continue;

        bool compatible = (myCollider.mask & solid.layer) != 0
                       && (solid.mask & myCollider.layer) != 0;
        if (!compatible) continue;
        if (!world.transforms.has(solidId)) continue;

        const Transformation &solidTr = world.transforms.get(solidId);
        for (const Box &solidBox : solid.boxes) {
            float solidHalfY   = solidBox.length.y * 0.5f;
            float solidCenterY = solidTr.position.y + solidBox.offset.y;

            // Overlap muss größer als verticalSkin sein — filtert Boden-Penetration heraus
            if (std::abs(myCenterY - solidCenterY) >= myHalfY + solidHalfY - verticalSkin) continue;

            float solidCenterX = solidTr.position.x + solidBox.offset.x;

            if (moveDeltaX > 0.0f) {
                float solidLeft = solidCenterX - solidBox.length.x * 0.5f;
                if (solidLeft < myEdge) continue; // Wand ist bereits hinter dem Player
                if (myEdge + moveDeltaX > solidLeft) {
                    float limited = solidLeft - myEdge;
                    safeDelta = std::min(safeDelta, limited);
                }
            } else {
                float solidRight = solidCenterX + solidBox.length.x * 0.5f;
                if (solidRight > myEdge) continue; // Wand ist bereits hinter dem Player
                if (myEdge + moveDeltaX < solidRight) {
                    float limited = solidRight - myEdge;
                    safeDelta = std::max(safeDelta, limited);
                }
            }
        }
    }
    return safeDelta;
}

// ─────────────────────────────────────────────────────────────
//  Schwerkraft
// ─────────────────────────────────────────────────────────────
inline void addGravityToEntity(EcsDatenbank &world, float deltaTime, Entity entityId) {
    Rigidbody *rb = world.rigidbodies.try_get(entityId, "rigidbody");
    if (!rb || !rb->useGravity) return;
    Transformation *tr = world.transforms.try_get(entityId, "transform");
    if (!tr) return;

    // Basis-Schwerkraft immer anwenden
    rb->velocity += GRAVITY_VEC * deltaTime;

    // Beim Fallen zusätzliche Schwerkraft (schnelleres Fallen als Steigen)
    if (rb->velocity.y < 0.0f)
        rb->velocity.y += GRAVITY_VEC.y * (FALL_GRAVITY_MULTIPLIER - 1.0f) * deltaTime;

    // Maximale Fallgeschwindigkeit begrenzen
    rb->velocity.y = std::max(rb->velocity.y, MAX_FALL_SPEED);

    glm::vec3 movement = rb->velocity * deltaTime;

    // CCD Y: Fallbewegung gegen Solids testen
    if (movement.y < 0.0f) {
        float safeY = sweepDownward(world, entityId, movement.y);
        if (safeY > movement.y) {
            rb-> velocity.y = 0.0f;
            rb->isGrounded = true;
            movement.y = safeY;
        }
    }

    // CCD X: horizontale Bewegung gegen Solids testen
    if (movement.x != 0.0f) {
        float safeX = sweepHorizontal(world, entityId, movement.x);
        if (std::abs(safeX) < std::abs(movement.x)) {
            rb->velocity.x = 0.0f;
            movement.x = safeX;
        }
    }

    tr->position += movement;
}

inline void simulateGravity(EcsDatenbank &world, float deltaTime) {
    if (deltaTime <= 0.0f) return;
    for (Entity entityId : world.rigidbodies.entities())
        addGravityToEntity(world, deltaTime, entityId);
}

// ─────────────────────────────────────────────────────────────
//  Kollisionsauflösung: Hitbox aus Solid herausschieben
// ─────────────────────────────────────────────────────────────
inline void onEnterSolidPushEntityOut(EcsDatenbank &ecs, Entity solidEntity, Entity hitboxEntity,
                                       glm::vec3 normal, float penetration) {
    if (!ecs.transforms.has(hitboxEntity)) return;
    auto &transform = ecs.transforms.get(hitboxEntity);

    const float slop = 0.001f;
    float correction = std::max(penetration - slop, 0.0f); // 100% Korrektur

    transform.position += normal * correction;

    if (ecs.rigidbodies.has(hitboxEntity)) {
        auto &rb = ecs.rigidbodies.get(hitboxEntity);
        float vDotN = glm::dot(rb.velocity, normal);

        // Velocity-Komponente entlang Normal stoppen (verhindert Wiedereintreten)
        if (vDotN < 0.0f)
            rb.velocity -= vDotN * normal;

        if (normal.y > 0.5f)
            rb.isGrounded = true;
    }
}

// ─────────────────────────────────────────────────────────────
//  Wand-Kollision: alle Collision Events auflösen
// ─────────────────────────────────────────────────────────────
inline void wallCollision(EcsDatenbank &ecs_data) {
    // isGrounded vor jeder Auflösung zurücksetzen
    for (Entity e : ecs_data.rigidbodies.entities())
        ecs_data.rigidbodies.get(e).isGrounded = false;


    for (CollisionEvent &ev : ecs_data.collisionEvents_Array) {
        if (!ecs_data.colliders.has(ev.entityA) || !ecs_data.colliders.has(ev.entityB)) continue;

        const CollisionBody &ca = ecs_data.colliders.get(ev.entityA);
        const CollisionBody &cb = ecs_data.colliders.get(ev.entityB);

        Entity solidEntity, hitboxEntity;
        if      (ca.colliderType == ColliderType::Solid   && cb.colliderType == ColliderType::Hitbox) { solidEntity = ev.entityA; hitboxEntity = ev.entityB; }
        else if (ca.colliderType == ColliderType::Hitbox  && cb.colliderType == ColliderType::Solid)  { solidEntity = ev.entityB; hitboxEntity = ev.entityA; }
        else continue;

        if (!ecs_data.transforms.has(hitboxEntity) || !ecs_data.transforms.has(solidEntity)) continue;

        // Normale immer von Solid → Hitbox ausrichten
        glm::vec3 normal = ev.normal;
        glm::vec3 dir = ecs_data.transforms.get(hitboxEntity).position
                      - ecs_data.transforms.get(solidEntity).position;
        if (glm::dot(dir, normal) < 0.0f)
            normal = -normal;

        onEnterSolidPushEntityOut(ecs_data, solidEntity, hitboxEntity, normal, ev.penetration);
    }
}

#endif // GAME_ENVIROMENT_PHYSIKS_H