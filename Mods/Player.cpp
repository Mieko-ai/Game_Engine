//
// Created by Konstantin on 06.12.2025.
//

#include "Player.h"

#include "GrabblingHook.h"
#include "ecs/Entity_Loader.h"
#include "GLFW/glfw3.h"
#include "glm/vec3.hpp"
#include "Resource Manager/InputManager.h"
#include "world/Overworld.h"


using namespace ecs;
Player::Player(ecs::Ecs_Datenbank &world, glm::vec3 pos) :world(&world), playerEntity(world.entityManager.createEntity()){

    //SPieler
    LoadRequest req;
    req.position = pos;
    req.entityId = playerEntity;
    req.path = "assets/objekte/player.style";

    Entity_Loader enty_loader;
    GpuLoadRequest gpu = enty_loader.loadEntity(req, world);
    GpuWorldUpdate gpuUpdate = enty_loader.loadGpuEntity(gpu);
    enty_loader.applyGpuUpdate(gpuUpdate, world);

    playerEntity = playerEntity;
    world.rigidbodies.insert(playerEntity, ecs::Rigidbody::Static());
    world.animation_states.insert_or_assign(playerEntity, ecs::AnimationStateComponent{"idle", 0});
    world.colors.insert(playerEntity, ecs::Color{glm::vec4(1.0f, .0f, .0f, 1.0f)});


    abilities.push_back(std::make_unique<GrabblingHook>(playerEntity, tagetEntiy, world));

}



void Player::update(float deltaTime, InputManager &inputManager) {
      //PLayerMovements

    auto &transform = world->transforms.get(playerEntity);
    auto &rigidbody = world->rigidbodies.get(playerEntity);
    // Kollision Boden


    // Bodenhöhe in deinem Spiel (kann später collider-basierend sein)
    const float groundLevel = 0.0f;


    if (inputManager.isKeyPressed(GLFW_KEY_RIGHT_SHIFT)) {
        rigidbody.velocity.y = 40.0f;
    }

    if (inputManager.isKeyPressed(GLFW_KEY_K)) {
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
            rigidbody.velocity.y += 40.0f;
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
        world->transforms.get(playerEntity).position += glm::vec3(movementDirection.x, 0, 0) * speed;
    }

    for (auto& abilityPtr : abilities) {
        abilityPtr->updateAbility(deltaTime);  // virtueller Aufruf, korrektes Verhalten
    }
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

/*
*/
