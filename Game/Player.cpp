//
// Created by Konstantin on 24.11.2026.
//

#include "Player.h"

#include "loading/CreateEntity.h"
#include "ecs/CollisionTags.h"
#include "world/ChunkManager.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

namespace {
    constexpr float kLedgeGraceSeconds = 0.06f;
    constexpr float kCoyoteTimeSeconds = 0.12f;
    constexpr float kJumpBufferSeconds = 0.12f;
    constexpr float kJumpCutMultiplier = 0.45f;
    constexpr float kCameraCollisionRadius = 0.25f;
    constexpr float kCameraMinCollisionDistance = 0.05f;
    constexpr float kCameraReturnSpeed = 12.0f;
    // Zusätzliche Y-Drehung, falls das Modell nicht entlang +Z schaut
    // (z. B. glm::pi<float>() für -Z). 0 = Modell schaut nach +Z.
    constexpr float kModelForwardYawOffset = 0.0f;

    glm::vec2 moveTowards(const glm::vec2& current, const glm::vec2& target,
                          float maxDelta) {
        const glm::vec2 delta = target - current;
        const float distance = glm::length(delta);
        if (distance <= maxDelta || distance <= 1e-6f)
            return target;
        return current + delta * (maxDelta / distance);
    }

    void moveColliderToChildEntity(flecs::entity player) {
        const Collider collider = player.get<Collider>();
        flecs::entity colliderEntity = player.world().entity().child_of(player);
        colliderEntity.set_name("PlayerCollider");
        colliderEntity.set<Collider>(collider);

        if (player.has<coll::Type, coll::Solid>())
            colliderEntity.add<coll::Type, coll::Solid>();
        if (player.has<coll::Type, coll::Hitbox>())
            colliderEntity.add<coll::Type, coll::Hitbox>();
        if (player.has<coll::Type, coll::Attackbox>())
            colliderEntity.add<coll::Type, coll::Attackbox>();
        if (player.has<coll::Type, coll::Trigger>())
            colliderEntity.add<coll::Type, coll::Trigger>();

        player.remove<Collider>();
        player.remove<coll::Type, coll::Solid>();
        player.remove<coll::Type, coll::Hitbox>();
        player.remove<coll::Type, coll::Attackbox>();
        player.remove<coll::Type, coll::Trigger>();
        player.remove<Collision>(flecs::Wildcard);
    }

    bool rayIntersectsAabb(const glm::vec3& origin, const glm::vec3& direction,
                           float maxDistance, const glm::vec3& boxMin,
                           const glm::vec3& boxMax, float& hitDistance) {
        float nearDistance = 0.0f;
        float farDistance = maxDistance;
        for (int axis = 0; axis < 3; ++axis) {
            if (std::abs(direction[axis]) < 1e-6f) {
                if (origin[axis] < boxMin[axis] || origin[axis] > boxMax[axis])
                    return false;
                continue;
            }

            float axisNear = (boxMin[axis] - origin[axis]) / direction[axis];
            float axisFar = (boxMax[axis] - origin[axis]) / direction[axis];
            if (axisNear > axisFar) std::swap(axisNear, axisFar);
            nearDistance = std::max(nearDistance, axisNear);
            farDistance = std::min(farDistance, axisFar);
            if (nearDistance > farDistance)
                return false;
        }

        if (farDistance < 0.0f || nearDistance > maxDistance)
            return false;
        hitDistance = nearDistance;
        return true;
    }
}

void Player::initialize(flecs::world& world, InputManager& inputManager,
                        Camera& camera, const glm::vec3& startPosition,
                        ChunkManager& chunkManager) {
    if (initialized_)
        return;

    world_ = &world;
    inputManager_ = &inputManager;
    camera_ = &camera;
    chunkManager_ = &chunkManager;
    solidColliderQuery_ = world.query_builder<Collider>()
        .with<coll::Type, coll::Solid>()
        .build();
    camera_->setMovable(false);
    cameraOrbitDistance_ = glm::length(cameraDistance_);
    if (cameraOrbitDistance_ > 0.0f) {
        cameraOrbitYaw_ = glm::degrees(std::atan2(cameraDistance_.z, cameraDistance_.x));
        cameraOrbitPitch_ = glm::degrees(std::asin(glm::clamp(
            cameraDistance_.y / cameraOrbitDistance_, -1.0f, 1.0f)));
    }
    cameraCollisionDistance_ = cameraOrbitDistance_;
    player_entity_ = CreateEntity::load(
        world,
        "assets/MiekoEngine/style/entity/player v0.0.json",
        startPosition,
        "player");


    // Absichts-Component sofort anlegen, damit update() sie nur noch
    // beschreiben muss. Ein spaeteres set() wuerde die Entity in eine andere
    // flecs-Tabelle verschieben und dort gehaltene Component-Referenzen
    // entwerten (gleicher Grund wie bei moveColliderToChildEntity).
    player_entity_.set<ecs::LocomotionIntent>({});
    initialized_ = true;
}

void Player::update(float dt) {
    // is_alive() fängt auch eine Entity ab, die CreateEntity::load nicht erzeugen konnte.
    if (!initialized_ || !player_entity_.is_alive())
        return;

    // Der JSON-Loader hängt den ersten Collider zunächst an die Player-Entity.
    // Für eine eigenständige Collider-Entity verschieben wir ihn nach dem
    // asynchronen Laden in ein Child; ownerOf() ordnet ihn weiter dem Player zu.
    // WICHTIG: Das muss VOR den get_mut()-Referenzen passieren. remove<>() verschiebt
    // die Entity in eine andere Tabelle; zuvor geholte Referenzen zeigen danach auf
    // fremde Daten (Flecs füllt die Lücke mit der letzten Entity der alten Tabelle).
    if (!colliderChildCreated_ && player_entity_.has<Collider>()) {
        moveColliderToChildEntity(player_entity_);
        colliderChildCreated_ = true;
    }

    if (!player_entity_.has<ecs::Transformation>() || !player_entity_.has<ecs::Rigidbody>())
        return;

    auto& transform = player_entity_.get_mut<ecs::Transformation>();
    auto& rb = player_entity_.get_mut<ecs::Rigidbody>();

    constexpr float jumpSpeed = 20.0f;
    const float safeDt = std::max(dt, 0.0f);
    if (inputManager_->isPressed(InputAction::Jump))
        jumpBufferRemaining_ = kJumpBufferSeconds;
    else
        jumpBufferRemaining_ = std::max(0.0f, jumpBufferRemaining_ - safeDt);

    if (!rb.isGrounded && rb.wasGrounded && rb.velocity.y <= 0.0f)
        rb.ledgeGraceRemaining = kLedgeGraceSeconds;

    if (rb.isGrounded)
        coyoteTimeRemaining_ = kCoyoteTimeSeconds;
    else
        coyoteTimeRemaining_ = std::max(0.0f, coyoteTimeRemaining_ - safeDt);

    // Erst die aktuelle Kameraeingabe anwenden, damit Bewegung und Drehung im
    // selben Frame der Orbit-Richtung folgen.
    const glm::vec3 cameraLook = inputManager_->getCameraInput(
        dt, camera_->MouseSensitivity, cameraStickSensitivity_);
    cameraOrbitYaw_ += cameraLook.x;
    // Positive Blick-Eingabe hebt die Blickrichtung; im Orbit muss die Kamera
    // dafür tiefer stehen. Die gerätespezifische Invertierung steckt im InputManager.
    cameraOrbitPitch_ = glm::clamp(cameraOrbitPitch_ - cameraLook.y, -80.0f, 80.0f);

    // WASD/Stick relativ zur horizontalen Blickrichtung umrechnen. Die Kamera-
    // Neigung beeinflusst die Laufrichtung nicht, damit der Spieler beim Blick
    // nach oben oder unten weiterhin mit voller Geschwindigkeit laufen kann.
    const glm::vec3 input = inputManager_->getMovementInput();

    const glm::vec3 worldUp(0.0f, 1.0f, 0.0f);
    const float orbitYaw = glm::radians(cameraOrbitYaw_);
    const float pitch = glm::radians(cameraOrbitPitch_);
    const glm::vec3 cameraOffset(
        cameraOrbitDistance_ * std::cos(pitch) * std::cos(orbitYaw),
        cameraOrbitDistance_ * std::sin(pitch),
        cameraOrbitDistance_ * std::cos(pitch) * std::sin(orbitYaw));

    // Der Orbit-Vektor zeigt vom Spieler zur Kamera. Der Spieler blickt in die
    // Gegenrichtung (Kamerarichtung + 180 Grad); die Seitenrichtung kommt aus
    // derselben horizontalen Kamerabasis.
    const glm::vec3 cameraVectorXZ(cameraOffset.x, 0.0f, cameraOffset.z);
    const glm::vec3 forward = -glm::normalize(cameraVectorXZ);
    const glm::vec3 right = glm::normalize(glm::cross(forward, worldUp));

    glm::vec3 moveDirection = forward * input.z + right * input.x;
    const float moveLength = glm::length(moveDirection);
    if (moveLength > 1.0f)
        moveDirection /= moveLength; // diagonal nicht schneller als geradeaus

    const bool crouching = inputManager_->isHeld(InputAction::Crouch);
    const bool sprinting = !crouching && inputManager_->isHeld(InputAction::Sprint);
    const float speed = movementSpeed_ * (crouching ? crouchMultiplier_
                                                    : sprinting ? sprintMultiplier_ : 1.0f);
    const glm::vec2 targetVelocity(moveDirection.x * speed, moveDirection.z * speed);
    const glm::vec2 currentVelocity(rb.velocity.x, rb.velocity.z);
    const bool hasMoveInput = glm::length(glm::vec2(input.x, input.z)) > 1e-3f;
    const bool reversing = hasMoveInput && glm::dot(currentVelocity, targetVelocity) < 0.0f;
    const float horizontalAcceleration = rb.isGrounded
        ? (!hasMoveInput || reversing ? groundDeceleration_ : groundAcceleration_)
        : (hasMoveInput ? airControlAcceleration_ : airDeceleration_);
    const glm::vec2 horizontalVelocity = moveTowards(
        currentVelocity, targetVelocity, horizontalAcceleration * safeDt);
    rb.velocity.x = horizontalVelocity.x;
    rb.velocity.z = horizontalVelocity.y;

    // Nur während einer Bewegung drehen. Kamerabewegungen im Stillstand ändern
    // die Ausrichtung des Spielers nicht.
    if (moveLength > 1e-3f) {
        const float playerYaw = std::atan2(moveDirection.x, moveDirection.z) +
                                kModelForwardYawOffset;
        // Kein negatives Yaw mehr: die Entity-Shader bauen die Rotationsmatrix
        // jetzt spaltenweise korrekt auf und wenden die Drehung so an, wie sie
        // hier gemeint ist (vorher war es die Transponierte, also die Inverse).
        const glm::quat targetRotation = glm::angleAxis(playerYaw, worldUp);
        const float turnAlpha = 1.0f - std::exp(-12.0f * std::max(dt, 0.0f));
        transform.rotation = glm::normalize(glm::slerp(
            transform.rotation, targetRotation, turnAlpha));
    }

    const bool jumpRequested = jumpBufferRemaining_ > 0.0f &&
                               (rb.isGrounded || coyoteTimeRemaining_ > 0.0f);
    if (jumpRequested) {
        jumpBufferRemaining_ = 0.0f;
        coyoteTimeRemaining_ = 0.0f;
        rb.ledgeGraceRemaining = 0.0f;
        rb.stepActive = false;
        rb.stepTargetHeight = 0.0f;
        rb.stepElapsed = 0.0f;
        rb.velocity.y = jumpSpeed;
    }
    if (rb.velocity.y > 0.0f && !inputManager_->isHeld(InputAction::Jump))
        rb.velocity.y = std::min(rb.velocity.y, jumpSpeed * kJumpCutMultiplier);

    // Die Animation steuert das AnimationStateSystem (Engine_/ecs/ecs_animation.cpp)
    // aus der Clip-Bibliothek des Animationsblatts. Hier wird nur die ABSICHT
    // gemeldet; Clipnamen, Tempo und Uebergangszeiten stehen in den Assets.
    // Flug, Scheitelpunkt und Landung leitet das System selbst aus dem
    // Rigidbody ab, damit NPCs dieselbe Logik ohne eigenen Code bekommen.
    // get_mut statt set: set() wuerde die Component erst anlegen und die Entity
    // damit in eine andere flecs-Tabelle schieben — die oben geholten
    // Referenzen transform/rb zeigten danach auf fremde Daten. Angelegt wird
    // sie deshalb einmalig in initialize().
    if (player_entity_.has<ecs::LocomotionIntent>()) {
        auto& intent = player_entity_.get_mut<ecs::LocomotionIntent>();
        intent.crouch = crouching;
        intent.jumpRequested = jumpRequested;
    }

    // Die Orbit-Winkel bestimmen die Position der Kamera auf einer Kugel um
    // den Spieler; ihre Blickrichtung wird direkt auf ihn gesetzt.
    glm::vec3 cameraDirection(0.0f, 0.0f, 1.0f);
    float targetCameraDistance = cameraOrbitDistance_;
    if (cameraOrbitDistance_ > 1e-4f) {
        cameraDirection = cameraOffset / cameraOrbitDistance_;
        float nearestHitDistance = cameraOrbitDistance_;

        // Mehrere Rays bilden die Querschnittsfläche eines kleinen Kamera-
        // Kolliders ab, damit auch Wandkanten die Kamera rechtzeitig stoppen.
        glm::vec3 cameraRight = glm::cross(cameraDirection, worldUp);
        if (glm::length(cameraRight) < 1e-4f)
            cameraRight = glm::vec3(1.0f, 0.0f, 0.0f);
        else
            cameraRight = glm::normalize(cameraRight);
        const glm::vec3 cameraUp = glm::normalize(glm::cross(cameraRight, cameraDirection));
        const glm::vec3 rayOffsets[] = {
            glm::vec3(0.0f), cameraRight * kCameraCollisionRadius,
            -cameraRight * kCameraCollisionRadius, cameraUp * kCameraCollisionRadius,
            -cameraUp * kCameraCollisionRadius
        };

        for (const glm::vec3& offset : rayOffsets) {
            int hitX = 0, hitY = 0, hitZ = 0;
            int hitNX = 0, hitNY = 0, hitNZ = 0;
            float hitDistance = cameraOrbitDistance_;
            if (chunkManager_->raycastBlock(
                    transform.position + offset, cameraDirection, cameraOrbitDistance_,
                    hitX, hitY, hitZ, hitNX, hitNY, hitNZ, &hitDistance)) {
                nearestHitDistance = std::min(
                    nearestHitDistance, hitDistance - kCameraCollisionRadius);
            }
        }

        // Solide Objekt-Collider werden als um den Kameraradius aufgeweitete
        // AABBs geprüft (Sphere-Cast-Näherung).
        solidColliderQuery_.each([&](flecs::entity colliderEntity, Collider& collider) {
            const flecs::entity owner = coll::ownerOf(colliderEntity);
            if (!owner.is_alive() || owner == player_entity_ ||
                !owner.has<ecs::Transformation>())
                return;

            const glm::vec3 center = owner.get<ecs::Transformation>().position + collider.offset;
            const glm::vec3 halfSize = glm::max(collider.size * 0.5f, glm::vec3(0.0f)) +
                                       glm::vec3(kCameraCollisionRadius);
            float hitDistance = 0.0f;


            if (rayIntersectsAabb(transform.position, cameraDirection,
                                  cameraOrbitDistance_, center - halfSize,
                                  center + halfSize, hitDistance))
                nearestHitDistance = std::min(nearestHitDistance, hitDistance);
        });

        targetCameraDistance = std::clamp(
            nearestHitDistance, kCameraMinCollisionDistance, cameraOrbitDistance_);
    }

    if (targetCameraDistance < cameraCollisionDistance_) {
        cameraCollisionDistance_ = targetCameraDistance;
    } else {
        cameraCollisionDistance_ = std::min(
            targetCameraDistance, cameraCollisionDistance_ + kCameraReturnSpeed * safeDt);
    }
    camera_->Position = transform.position + cameraDirection * cameraCollisionDistance_;
    camera_->lookAtPosition(transform.position);
    camera_->setMovable(false);
    // WorldBase aktualisiert den Kamera-Snapshot VOR onUpdate, also bevor diese
    // Funktion die Kamera an den Spieler setzt. Ohne das Nach-Publizieren hier
    // rendert der Render-Thread gegen eine zwei Ticks alte Kameralage.
    camera_->publishView();
}
