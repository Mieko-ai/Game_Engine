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

void Dash::useAbility() {
    if (isAbilityActive || reactiveTimer.isRunning()) return;
    input = false;
    isAbilityActive = true;
    elapsed = 0.f;
    accelerationTime.start(accelerationSeconds);
    if (ecs_datenbank_->animation.has(*player)) {
        auto &anim = ecs_datenbank_->animation.get(*player);
        anim.defaultClipName = "roll";
        anim.currentClipName = "roll";
        anim.currentTime = 0.0f;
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

    if (accelerationTime.isFinished()) {
        isAbilityActive = false;
        input = true;
        reactiveTimer.start(reactivate);
        if (ecs_datenbank_->animation.has(*player)) {
            auto &anim = ecs_datenbank_->animation.get(*player);
            anim.defaultClipName = "idle";
            anim.currentClipName = "idle";
            anim.currentTime = 0.0f;
        }
    }
}

void Dash::build_render_data(float deltaTime) {
    Abilities::build_render_data(deltaTime);
}