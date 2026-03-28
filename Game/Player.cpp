//
// Created by Konstantin on 06.12.2025.
//


#include "Player.h"

#include <iostream>

#include "../Engine/src/Resources/CreateEntity.h"
#include "Resources/InputManager.h"
#include "GrapplingHook.h"

using namespace ecs;

Player::Player(EcsDatenbank &ecs_datenbank, glm::vec3 pos, Camera &camera) :world(ecs_datenbank), playerEntity(ecs_datenbank.entityManager.createEntity()){



    abilities_.push_back(std::make_unique<GrapplingHook>(playerEntity, tagetEntiy, ecs_datenbank, camera));

}



void Player::update(float deltaTime, InputManager &inputManager) {
      //PLayerMovements
    auto &transform = world.transforms.get(playerEntity);
    auto &rigidbody = world.rigidbodies.get(playerEntity);
    // Kollision Boden



    if (rigidbody.isGrounded && inputManager.inputJumpTriggered()) {
        rigidbody.velocity.y = 60.0f;

    }

    if (inputManager.inputAbility01Triggered()) {
        int i = 0;
        if (i < abilities_.size()) {
            abilities_[0]->useAbility();
        }
    }



    //   updateGrapple(deltatime);
    float speed = 0.5f;



    glm::vec2 movementDirection = inputManager.getDirectionalInput();



    if (inputManager.inputSprintTriggered() && input) {
        speed = 1.0f;
    }
    // kleine Toleranz, damit Floating-Point-Mist nicht nervt
    float epsilon = 0.3f;

    bool hasX = std::abs(movementDirection.x) > epsilon;
    bool hasY = std::abs(movementDirection.y) > epsilon;

    // Nur reagieren, wenn NUR horizontale Bewegung (kein diagonales Input)
    if (hasX && !hasY) {
        // Rechtsbewegung → sprite nach rechts schauen lassen
        if (movementDirection.x > 0.0f) {
            transform.scale.x = std::abs(transform.scale.x);
        }
        // Linkebewegung → sprite spiegeln
        else {
            transform.scale.x = -std::abs(transform.scale.x);
        }
    }
    if (input) {
        world.transforms.get(playerEntity).position += glm::vec3(movementDirection.x, 0, 0) * speed;
    }
}

Entity * Player::player_entity_ptr() {
    return &playerEntity;
}

Entity Player::player_entity() const {
    return playerEntity;
}

Entity & Player::taget_entiy() {
    return tagetEntiy;
}

void Player::set_taget_entiy(Entity taget_entiy) {
    tagetEntiy = taget_entiy;
}

void Player::renderPlayer(double delta_time) {
    if ( abilities_.size() != 0) {
        for (const auto& ability : abilities_) {
            ability->build_render_data(delta_time);
        }
    }
}

const std::vector<std::unique_ptr<Abilities>>& Player::abilities() const {
    return abilities_;
}



/*
*/
