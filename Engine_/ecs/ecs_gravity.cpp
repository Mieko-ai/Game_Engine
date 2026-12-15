//
// Created by Konstantin on 19.05.2026.
//


#include "ecs_gravity.h"
#include <resources/EcsComponents.h>
#include <algorithm>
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
         while (it.next()) {
             auto rigidbody = it.field<ecs::Rigidbody>(0);
             float dt = it.delta_time();

             for (auto i : it) {
                 // TerrainResolution setzt den Zustand später in diesem Tick
                 // wieder, falls der Körper tatsächlich auf einer Fläche steht.
                 rigidbody[i].wasGrounded = rigidbody[i].isGrounded;
                 rigidbody[i].isGrounded = false;
                 if (!rigidbody[i].useGravity) continue;  // return → continue!

                 if (rigidbody[i].ledgeGraceRemaining > 0.0f &&
                     rigidbody[i].velocity.y <= 0.0f) {
                     rigidbody[i].ledgeGraceRemaining = std::max(
                         0.0f, rigidbody[i].ledgeGraceRemaining - dt);
                     rigidbody[i].velocity.y = 0.0f;
                 } else {
                     rigidbody[i].ledgeGraceRemaining = 0.0f;
                     rigidbody[i].velocity += GRAVITY_VEC * dt;

                     if (rigidbody[i].velocity.y < 0.0f)
                         rigidbody[i].velocity.y +=
                             GRAVITY_VEC.y * (FALL_GRAVITY_MULTIPLIER - 1.0f) * dt;
                 }

                 rigidbody[i].velocity.y = std::max(rigidbody[i].velocity.y, MAX_FALL_SPEED);

                 rigidbody[i].movement = rigidbody[i].velocity * dt;

                 if (rigidbody[i].stepActive) {
                     const float duration = std::max(rigidbody[i].stepDuration, 1e-3f);
                     const float oldProgress = std::clamp(
                         rigidbody[i].stepElapsed / duration, 0.0f, 1.0f);
                     rigidbody[i].stepElapsed = std::min(
                         rigidbody[i].stepElapsed + dt, duration);
                     const float newProgress = std::clamp(
                         rigidbody[i].stepElapsed / duration, 0.0f, 1.0f);
                     const float oldEase = oldProgress * oldProgress * (3.0f - 2.0f * oldProgress);
                     const float newEase = newProgress * newProgress * (3.0f - 2.0f * newProgress);

                     // Während des Step-ups bleibt Bodenkontakt erhalten. Die
                     // Aufwärtsbewegung ersetzt in diesem kurzen Zeitraum die
                     // Schwerkraft, damit der Lift nicht vom Fallimpuls aufgezehrt wird.
                     rigidbody[i].velocity.y = 0.0f;
                     rigidbody[i].movement.y =
                         rigidbody[i].stepTargetHeight * (newEase - oldEase);
                     rigidbody[i].isGrounded = true;

                     if (newProgress >= 1.0f) {
                         rigidbody[i].stepActive = false;
                         rigidbody[i].stepTargetHeight = 0.0f;
                         rigidbody[i].stepElapsed = 0.0f;
                     }
                 }
             }
         }
     });
}
