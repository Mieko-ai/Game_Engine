//
// Created by Konstantin on 03.04.2026.
//

#include "Dash.h"
#include "../globals.h"

Dash::Dash(Entity &playerRef, ecs::EcsDatenbank &ecs_datenbank)
    : player(&playerRef),
      ecs_datenbank_(&ecs_datenbank) {
}

void Dash::setDirection(glm::vec3 dir) {
    if (glm::length(glm::vec2(dir.x, dir.y)) < 0.1f) {
        dashDirection = glm::vec3(1.f, 0.f, 0.f);
        return;
    }
    float angle = std::atan2(dir.y, dir.x);
    float snapped = std::round(angle / (glm::pi<float>() / 4.f)) * (glm::pi<float>() / 4.f);
    dashDirection = glm::vec3(std::cos(snapped), std::sin(snapped), 0.f);
}

void Dash::spawnAttackbox() {
    attackboxEntity = ecs_datenbank_->entityManager.createEntity();

    auto &playerTransform = ecs_datenbank_->transforms.get(*player);
    ecs::Transformation t;
    t.position = playerTransform.position;
    ecs_datenbank_->transforms.insert(attackboxEntity, t);

    ecs::CollisionBody attackbox(LAYER_PLAYER, LAYER_ENTITY, ColliderType::Attackbox);
    Box box;
    box.length = glm::vec3(7.f, 2.f, 1.f);
    box.offset = glm::vec3(0.f, 0.f, 0.f);
    attackbox.boxes.push_back(box);
    ecs_datenbank_->colliders.insert(attackboxEntity, std::move(attackbox));
}

void Dash::destroyAttackbox() {
    if (attackboxEntity == kInvalidEntity) return;
    ecs_datenbank_->destroyEntity(attackboxEntity);
    attackboxEntity = kInvalidEntity;
}

void Dash::useAbility() {
    if (isAbilityActive || reactiveTimer.isRunning()) return;
    input = false;
    isAbilityActive = true;
    elapsed = 0.f;
    accelerationTime.start(accelerationSeconds);
    spawnAttackbox();

    if (ecs_datenbank_->animation.has(*player)) {
        ecs_datenbank_->animation.setLoop(*player, "roll");
    }
}

void Dash::updateAbility(float deltaTime, RenderSnapshot &renderSnapShot) {
    if (!isAbilityActive) return;

    elapsed += deltaTime;
    float t = elapsed / accelerationSeconds;
    float curve = std::sin(t * glm::pi<float>());

    glm::vec3 &vel = ecs_datenbank_->rigidbodies.get(*player).velocity;
    vel.x = dashDirection.x * dashSpeed * curve;
    vel.y = dashDirection.y * dashSpeed * curve;

    if (attackboxEntity != kInvalidEntity && ecs_datenbank_->transforms.has(attackboxEntity)) {
        ecs_datenbank_->transforms.get(attackboxEntity).position =
            ecs_datenbank_->transforms.get(*player).position;
    }

    if (accelerationTime.isFinished()) {
        destroyAttackbox();
        isAbilityActive = false;
        reactiveTimer.start(reactivate);
        if (ecs_datenbank_->animation.has(*player) && !ecs_datenbank_->animation.isDeathActive(*player)) {
            input = true;
            bool isGrounded = ecs_datenbank_->rigidbodies.get(*player).isGrounded;
            ecs_datenbank_->animation.setLoop(*player, isGrounded ? "idle" : "jump_fall");
        }
    }
}

void Dash::build_render_data(float deltaTime) {
    Abilities::build_render_data(deltaTime);
}