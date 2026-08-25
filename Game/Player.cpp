//
// Created by Konstantin on 06.12.2025.
//

/*
#include "Player.h"

#include <cassert>
#include <iostream>

#include "../Engine/src/Resources/CreateEntity.h"
#include "../Engine_/resources/InputManager.h"
#include "Abilities/GrapplingHook.h"
#include "Physiks/PhysiksSystem.h"

using namespace ecs;



Player::Player(EcsDatenbank &ecs_datenbank, Entity entity, Camera &camera, WorldBase &world) :world(ecs_datenbank), playerEntity(entity){
    assert(ecs_datenbank.transforms.has(entity)  && "Player entity missing: Transform");
    assert(ecs_datenbank.shader_key.has(entity)  && "Player entity missing: Shader");
    assert(ecs_datenbank.rigidbodies.has(entity) && "Player entity missing: Rigidbody");
    assert(ecs_datenbank.colliders.has(entity)   && "Player entity missing: Collider");

    auto hook = std::make_unique<GrapplingHook>(playerEntity, tagetEntiy, ecs_datenbank, camera, world);
    grabblinghookAbillity = hook.get();
    abilities_.push_back(std::move(hook));

    auto tp = std::make_unique<MiniTP>(playerEntity, ecs_datenbank);
    miniTPAbillity = tp.get();
    abilities_.push_back(std::move(tp));

    auto dashAbility = std::make_unique<Dash>(playerEntity, ecs_datenbank);
    dash = dashAbility.get();
    abilities_.push_back(std::move(dashAbility));
}

Player::Player(EcsDatenbank &ecs_datenbank, Entity entity, Camera &camera) : world(ecs_datenbank), playerEntity(entity) {
    assert(ecs_datenbank.transforms.has(entity)  && "Player entity missing: Transform");
    assert(ecs_datenbank.shader_key.has(entity)  && "Player entity missing: Shader");
    assert(ecs_datenbank.rigidbodies.has(entity) && "Player entity missing: Rigidbody");
    assert(ecs_datenbank.colliders.has(entity)   && "Player entity missing: Collider");

    auto hook = std::make_unique<GrapplingHook>(playerEntity, tagetEntiy, ecs_datenbank, camera);
    grabblinghookAbillity = hook.get();
    abilities_.push_back(std::move(hook));

    auto tp = std::make_unique<MiniTP>(playerEntity, ecs_datenbank);
    miniTPAbillity = tp.get();
    abilities_.push_back(std::move(tp));

    auto dashAbility = std::make_unique<Dash>(playerEntity, ecs_datenbank);
    dash = dashAbility.get();
    abilities_.push_back(std::move(dashAbility));
}


void Player::update(float deltaTime, InputManager &inputManager) {
    if (!input) return;

    // Death-Animation hat oberste Priorität — kein Input oder Animations-Logik erlaubt
    if (world.animation.has(playerEntity) && world.animation.isDeathActive(playerEntity)) return;

      //PLayerMovements
    auto &transform = world.transforms.get(playerEntity);
    auto &rigidbody = world.rigidbodies.get(playerEntity);
    // Kollision Boden



    bool jumpHeld = inputManager.inputJumpHeld();
    if (rigidbody.isGrounded && jumpHeld && !jumpButtonWasHeld) {
        if (world.animation.has(playerEntity)) {
            world.animation.setLoop(playerEntity, "jump_fall");
            world.animation.playOneShot(playerEntity, "jump");
        }
        rigidbody.velocity.y = JUMP_FORCE;
    }
    if (!rigidbody.isGrounded && jumpButtonWasHeld && !jumpHeld && rigidbody.velocity.y > 0.0f) {
        rigidbody.velocity.y *= 0.25f;
    }
    jumpButtonWasHeld = jumpHeld;

    if (!isAnyAbilityActive() && world.animation.has(playerEntity)) {
        auto &anim = world.animation.get(playerEntity);

        if (!rigidbody.isGrounded && anim.defaultClipName != "jump_fall") {
            world.animation.setLoop(playerEntity, "jump_fall");
            if (rigidbody.velocity.y > 0.0f)
                world.animation.playOneShot(playerEntity, "jump");
        }

        if (rigidbody.isGrounded && anim.defaultClipName == "jump_fall" && rigidbody.velocity.y <= 0.0f
            && !world.animation.isDeathActive(playerEntity)) {
            world.animation.setLoop(playerEntity, "idle");
            world.animation.playOneShot(playerEntity, "grounding");
        }
    }

    if (!isAnyAbilityActive() && inputManager.inputAbility01Triggered()) {

        grabblinghookAbillity->useAbility();

    }
    if (!isAnyAbilityActive() &&inputManager.isGamepadButtonHeld(GLFW_GAMEPAD_BUTTON_Y)) {
        glm::vec2 inputDiretion = inputManager.getLeftStickDirection();
        miniTPAbillity->setInputDirection(inputDiretion);
        miniTPAbillity->useAbility();
    }

    if (!isAnyAbilityActive() && inputManager.inputDashTriggered()) {
        glm::vec2 inputDiretion = inputManager.getLeftStickDirection();
        dash->setDirection(glm::vec3(inputDiretion,0));
        dash->useAbility();
    }




    float speed = PLAYER_SPEED;
    glm::vec2 rawDir = inputManager.getDirectionalInput();
    glm::vec2 movementDirection = glm::length(rawDir) > 0.001f ? glm::normalize(rawDir) : rawDir;

    if (inputManager.inputSprintTriggered() && input) {
        speed = PLAYER_SPEED * PLAYER_SPRINT_MULTIPLICATION;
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

    if (rigidbody.isGrounded && !isAnyAbilityActive() && world.animation.has(playerEntity)) {
        auto &anim = world.animation.get(playerEntity);
        if (anim.defaultClipName != "jump_fall") {
            const std::string targetClip = hasX ? "run" : "idle";
            if (anim.defaultClipName != targetClip) {
                world.animation.setLoop(playerEntity, targetClip);
            }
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

bool Player::isAnyAbilityActive() const {
    for (const auto& ability : abilities_) {
        if (ability->isAbilityActive) return true;
    }
    return false;
}

const std::vector<std::unique_ptr<Abilities>>& Player::abilities() const {
    return abilities_;
}



/*
*/
