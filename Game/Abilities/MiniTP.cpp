//
// Created by Konstantin on 03.04.2026.
//

#include "MiniTP.h"
#include "Physiks/PhysiksSystem.h"


MiniTP::MiniTP(Entity &playerRef, ecs::EcsDatenbank &ecs_datenbank)
    : player(&playerRef),
      ecs_datenbank_(&ecs_datenbank) {
}

void MiniTP::useAbility() {
    if (this->isAbilityActive) return;
    isAbilityActive = true;
    simpleTimer.start(offSeconds);
    std::cout << "Abilitiy aufgerufen" << std::endl;
    std::cout << "Direction: " << this->direction.x << " Y: " << direction.y << std::endl;
    if (glm::length(direction) == 0.f) return;
    std::cout << "Direction ungleich 0,0 " << std::endl;
    glm::vec2 finalDirection = glm::normalize(direction) * this->distance;
    glm::vec3 &playerPosition = ecs_datenbank_->transforms.get(*player).position;

    float safeX = sweepHorizontal(*ecs_datenbank_, *player, finalDirection.x);
    float safeY = (finalDirection.y < 0.f)
                  ? sweepDownward(*ecs_datenbank_, *player, finalDirection.y)
                  : finalDirection.y;

    bool collidesX = std::abs(safeX) < std::abs(finalDirection.x) - 0.01f;
    bool groundedAndDown = (finalDirection.y < 0.f) && ecs_datenbank_->rigidbodies.get(*player).isGrounded;
    bool collidesY = groundedAndDown || ((finalDirection.y < 0.f) && (safeY > finalDirection.y + 0.01f));
    if (collidesX || collidesY) return;

    playerPosition += glm::vec3(safeX, safeY, 0.f);
    ecs_datenbank_->rigidbodies.get(*player).useGravity = false;
    gravityDisabled = true;
    offGravityTimer.start(offGravity);

    if (ecs_datenbank_->animation.has(*player)) {
        auto &anim = ecs_datenbank_->animation.get(*player);
        anim.defaultClipName = "idle";
        anim.currentClipName = "tp";
        anim.currentTime = 0.0f;
    }

}

void MiniTP::updateAbility(float deltaTime, RenderSnapshot &renderSnapShot) {
    if (simpleTimer.isFinished() && isAbilityActive) {
        isAbilityActive = false;
        if (ecs_datenbank_->animation.has(*player)) {
            auto &anim = ecs_datenbank_->animation.get(*player);
            anim.defaultClipName = "idle";
            anim.currentClipName = "idle";
            anim.currentTime = 0.0f;
        }
    }
    if (gravityDisabled && offGravityTimer.isFinished()) {
        ecs_datenbank_->rigidbodies.get(*player).useGravity = true;
        gravityDisabled = false;
    }
}
void MiniTP::build_render_data(float deltaTime) {
    Abilities::build_render_data(deltaTime);
}

void MiniTP::setInputDirection(glm::vec2 direction) {
    this->direction = direction;
}
