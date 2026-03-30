//
// Created by Konstantin on 06.12.2025.
//


#include "Player.h"

#include <cassert>
#include <iostream>

#include "../Engine/src/Resources/CreateEntity.h"
#include "Resources/InputManager.h"
#include "GrapplingHook.h"
#include "Physiks/PhysiksSystem.h"

using namespace ecs;

Player::Player(EcsDatenbank &ecs_datenbank, glm::vec3 pos, Camera &camera) :world(ecs_datenbank), playerEntity(ecs_datenbank.entityManager.createEntity()){



    abilities_.push_back(std::make_unique<GrapplingHook>(playerEntity, tagetEntiy, ecs_datenbank, camera));

}

Player::Player(EcsDatenbank &ecs_datenbank, Entity entity, Camera &camera) :world(ecs_datenbank), playerEntity(entity){
    assert(ecs_datenbank.transforms.has(entity)                                        && "Player entity missing: Transform");
    assert(ecs_datenbank.shader_key.has(entity)                                        && "Player entity missing: Shader");
    assert(ecs_datenbank.rigidbodies.has(entity)                                       && "Player entity missing: Rigidbody");
    assert(ecs_datenbank.colliders.has(entity)                                         && "Player entity missing: Collider");

    std::cout << "debug" << std::endl;
    abilities_.push_back(std::make_unique<GrapplingHook>(playerEntity, tagetEntiy, ecs_datenbank, camera));
}


void Player::update(float deltaTime, InputManager &inputManager) {
      //PLayerMovements
    auto &transform = world.transforms.get(playerEntity);
    auto &rigidbody = world.rigidbodies.get(playerEntity);
    // Kollision Boden



    bool jumpHeld = inputManager.inputJumpHeld();
    if (rigidbody.isGrounded && jumpHeld && !jumpButtonWasHeld) {
        rigidbody.velocity.y = JUMP_FORCE;
    }
    if (!rigidbody.isGrounded && jumpButtonWasHeld && !jumpHeld && rigidbody.velocity.y > 0.0f) {
        rigidbody.velocity.y *= 0.25f;
    }
    jumpButtonWasHeld = jumpHeld;

    if (inputManager.inputAbility01Triggered()) {
        int i = 0;
        if (i < abilities_.size()) {
            abilities_[0]->useAbility();
        }
    }




    float speed = PLAYER_SPEED;
    glm::vec2 movementDirection = inputManager.getDirectionalInput();

    if (inputManager.inputSprintTriggered() && input) {
        speed = PLAYER_SPEED * 2;
    }
    // kleine Toleranz, damit Floating-Point-Mist nicht nervt
    float epsilon = 0.3f;

    bool hasX = std::abs(movementDirection.x) > epsilon;

    if (hasX) {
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
        rigidbody.velocity.x = movementDirection.x * speed;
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
