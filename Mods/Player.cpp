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
Player::Player(ecs::Ecs_Datenbank &ecs_datenbank, glm::vec3 pos) :world(&ecs_datenbank), playerEntity(ecs_datenbank.entityManager.createEntity()){

    //SPieler
    LoadRequest req;
    req.position = pos;
    req.entityId = playerEntity;
    req.path = "assets/objekte/player.style";

    Entity_Loader enty_loader;
    GpuLoadRequest gpu = enty_loader.loadEntity(req, ecs_datenbank);
    GpuWorldUpdate gpuUpdate = enty_loader.loadGpuEntity(gpu);
    enty_loader.applyGpuUpdate(gpuUpdate, ecs_datenbank);

    playerEntity = playerEntity;
    ecs_datenbank.rigidbodies.insert(playerEntity, ecs::Rigidbody::Dynamic());
    ecs_datenbank.animation_states.insert_or_assign(playerEntity, ecs::AnimationStateComponent{"idle", 0});
    ecs_datenbank.colors.insert(playerEntity, ecs::Color{glm::vec4(1.0f, .0f, .0f, 1.0f)});


    abilities.push_back(std::make_unique<GrabblingHook>(playerEntity, tagetEntiy, ecs_datenbank));


    ecs_datenbank.colliders.remove(playerEntity);
    Collider collider;
    auto scale = ecs_datenbank.transforms.get(playerEntity).scale;
    scale.z = scale.x;
    collider.boxes.push_back(Box{scale, glm::vec3(0)});
    collider.colliderType = ColliderType::Hitbox;
    collider.layer = CollisionLayer::LAYER_PLAYER;
    collider.mask = LAYER_WALL;

    ecs_datenbank.colliders.insert_or_assign(playerEntity, collider);

    std::cout << "Player: " << playerEntity << "\n";
}



void Player::update(float deltaTime, InputManager &inputManager) {
      //PLayerMovements

    auto &transform = world->transforms.get(playerEntity);
    auto &rigidbody = world->rigidbodies.get(playerEntity);
    // Kollision Boden


    // Bodenhöhe in deinem Spiel (kann später collider-basierend sein)
    const float groundLevel = 0.0f;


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
