//
// Created by Konstantin on 19.05.2026.
//


#include "ecs_gravity.h"
#include <Ecs/EcsComponents.h>
#include <iostream>

#ifndef PHYSICS_CONSTANTS_DEFINED
#define PHYSICS_CONSTANTS_DEFINED
static const glm::vec3 GRAVITY_VEC(0.0f, -60.0f, 0.0f);
static const float FALL_GRAVITY_MULTIPLIER = 2.0f; // Schnelleres Fallen als Steigen
static const float MAX_FALL_SPEED          = -600.0f; // Begrenzt maximale Fallgeschwindigkeit (CCD-Sicherheit)
//player variables
static const float JUMP_FORCE = 20.0f;
static const float PLAYER_SPEED = 7.0f;
static const int PLAYER_SPRINT_MULTIPLICATION = 2;
#endif

void ecs_gravity::onRegister(flecs::world& world) {

    world.system<ecs::Rigidbody>("GravitySystem")
     .kind(flecs::OnUpdate)
     .run([](flecs::iter& it) {
         std::cout << "[Gravity] Test ausgabe: Gravity" << std::endl;

         while (it.next()) {
             auto rigidbody = it.field<ecs::Rigidbody>(0);
             float dt = it.delta_time();

             for (auto i : it) {
                 if (!rigidbody[i].useGravity) continue;  // return → continue!

                 rigidbody[i].velocity += GRAVITY_VEC * dt;

                 if (rigidbody[i].velocity.y < 0.0f)
                     rigidbody[i].velocity.y += GRAVITY_VEC.y * (FALL_GRAVITY_MULTIPLIER - 1.0f) * dt;

                 rigidbody[i].velocity.y = std::max(rigidbody[i].velocity.y, MAX_FALL_SPEED);
                 std::cout << "[Gravity] Test ausgabe: Entity wird auf gerufen" << std::endl;
             }
         }
     });
}