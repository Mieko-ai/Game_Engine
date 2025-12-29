//
// Created by Konstantin on 06.12.2025.
//

#include "GrabblingHook.h"

#include "Player.h"
#include "glm/glm.hpp"


void GrabblingHook::grappleLogic() {
    float distance = glm::distance(playerGrapple.grapplePos, ecs_datenbank_->transforms.get(*player).position);

    glm::vec3 dir = (playerGrapple.grapplePos - ecs_datenbank_->transforms.get(*player).position);

    glm::vec3 normalizedDir = glm::normalize(dir);
    if (distance > 5.0f) {
        playerGrapple.grappleVel = normalizedDir * 150.0f;
    } else {
        playerGrapple.grappleVel = glm::vec3(0.0f);
        ecs_datenbank_->rigidbodies.get(*player).velocity = glm::vec3(0.0f);
        isPLayerAttached = false;
        input = true;
    }
}

void GrabblingHook::useAbility() {
    Entity anchorEntity = *targetEntity;
    Entity playerEntity = *player;

    glm::vec3 playerPosition = ecs_datenbank_->transforms.get(playerEntity).position;
    glm::vec3 anchorPosition = ecs_datenbank_->transforms.get(anchorEntity).position;

    playerGrapple.grapplePos = anchorPosition;
    playerGrapple.isGrappleActive = true;
    isPLayerAttached = true;

    ecs_datenbank_->rigidbodies.get(playerEntity).velocity = glm::vec3(0.0f);
    input = false;
    restLength = glm::length(anchorPosition - playerPosition); // Seillänge beim Schuss
}

void GrabblingHook::updateAbility(float deltaTime) {
    ecs_datenbank_->transforms.get(*player).position += playerGrapple.grappleVel * deltaTime;

    if (isPLayerAttached) grappleLogic();

}


/*

 void New2DTextWorld::updateGrapple(float deltaTime) {
    auto &playerTransform = world.transforms.get(player);
    auto &playerRigidbody = world.rigidbodies.get(player);

    glm::vec3 playerPosition = playerTransform.position; // darf Kopie sein
    glm::vec3 &playerVelocity = playerRigidbody.velocity; // REFERENZ!

    glm::vec3 grapplePoint = playerGrapple.grapplePos;

    glm::vec3 vectorToGrapple = grapplePoint - playerPosition;
    float currentDistance = glm::length(vectorToGrapple);

    if (!playerGrapple.isGrappleActive || currentDistance <= 0.0001f) {
        return;
    }

    glm::vec3 directionToGrapple = vectorToGrapple / currentDistance; // sichere Normierung

    float stretch = currentDistance - restLength;
    if (stretch > 0.0f) {
        float velocityAlongRope = glm::dot(playerVelocity, directionToGrapple);

        glm::vec3 springForce = -stiffness * stretch * directionToGrapple;
        glm::vec3 dampingForce = -dampingFactor * velocityAlongRope * directionToGrapple;

        glm::vec3 totalHookForce = springForce + dampingForce;

        glm::vec3 hookAcceleration = totalHookForce; // mass = 1 angenommen
        playerVelocity += hookAcceleration * deltaTime; // wirkt jetzt WIRKLICH im Rigidbody
    }
}

void New2DTextWorld::DistanzConstraint() {
    if (!playerGrapple.isGrappleActive) return;

    auto &playerTransform = world.transforms.get(player);
    auto &playerRigidbody = world.rigidbodies.get(player);

    glm::vec3 &playerPosition = playerTransform.position; // REFERENZ
    glm::vec3 &playerVelocity = playerRigidbody.velocity; // REFERENZ
    glm::vec3 grapplePoint = playerGrapple.grapplePos;

    glm::vec3 vectorToGrapple = grapplePoint - playerPosition;
    float currentDistance = glm::length(vectorToGrapple);

    if (currentDistance <= 0.0001f) return;

    glm::vec3 directionToGrapple = vectorToGrapple / currentDistance;

    float maxRopeLength = 100.0f;
    if (currentDistance > maxRopeLength) {
        glm::vec3 correctedPosition = grapplePoint - directionToGrapple * maxRopeLength;
        playerPosition = correctedPosition; // direkt zurück in Transform

        float vAlongRope = glm::dot(playerVelocity, directionToGrapple);
        if (vAlongRope > 0.0f) {
            playerVelocity -= vAlongRope * directionToGrapple;
        }
    }
}
 */
