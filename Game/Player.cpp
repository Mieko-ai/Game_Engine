//
// Created by Konstantin on 06.12.2025.
//


#include "Player.h"

#include <iostream>

#include "../trash/CreateEntity.h"
#include "Resources/InputManager.h"
#include "GrapplingHook.h"

using namespace ecs;

Player::Player(EcsDatenbank &ecs_datenbank, glm::vec3 pos, Camera &camera) :world(ecs_datenbank), playerEntity(ecs_datenbank.entityManager.createEntity()){

    auto scale = glm::vec3(5);
    auto offset = glm::vec3(0, -2, 0);

    CreateEntity::configureEntityandCreate(
        playerEntity,
        ecs_datenbank,
        "assets/objekte/player.style",
        pos,
        CollisionBody(LAYER_PLAYER, LAYER_WALL, ColliderType::Hitbox),
        Box{scale, offset},
        Rigidbody::Static()); //rigigbody


    abilities.push_back(std::make_unique<GrapplingHook>(playerEntity, tagetEntiy, ecs_datenbank, camera));
    std::cout << "Player: " << playerEntity << "\n";

}



void Player::update(float deltaTime, InputManager &inputManager) {
      //PLayerMovements

    auto &transform = world.transforms.get(playerEntity);
    auto &rigidbody = world.rigidbodies.get(playerEntity);
    // Kollision Boden



    if (inputManager.inputSprintTriggered()) {
        rigidbody.velocity.y = 40.0f;
    }

    if (inputManager.inputAbility01Triggered()) {
        int i = 0;
        if (i < abilities.size()) {
            abilities[0]->useAbility();
        }
    }



    //   updateGrapple(deltatime);
    float speed = 0.5f;



    glm::vec2 movementDirection = inputManager.getDirectionalInput();

    if (rigidbody.isGrounded) {
        if (inputManager.inputJumpTriggered() && input) {
            rigidbody.velocity += jumpforce;
        }
    }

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

const std::vector<std::unique_ptr<Abilities>>& Player::abilities1() const {
    return abilities;
}



/*
*/
