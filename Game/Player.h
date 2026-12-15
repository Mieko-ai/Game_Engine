//
// Created by Konstantin on 24.11.2026.
//

#ifndef GAME_ENGINE_PLAYER_H
#define GAME_ENGINE_PLAYER_H

#include "Game-Engine.h"
#include <resources/EcsComponents.h>
class ChunkManager;

class Player {
public:
    Player() = default;

    // Nach WorldBase::setUpWorld aufrufen, damit Komponenten bereits registriert sind.
    void initialize(flecs::world& world, InputManager& inputManager,
                    Camera& camera, const glm::vec3& startPosition,
                    ChunkManager& chunkManager);

    void update(float dt);

private:
    flecs::world* world_ = nullptr;
    flecs::entity player_entity_;
    flecs::query<Collider> solidColliderQuery_;

    InputManager* inputManager_ = nullptr;
    Camera* camera_ = nullptr;
    ChunkManager* chunkManager_ = nullptr;
    bool initialized_ = false;
    bool colliderChildCreated_ = false;
    float coyoteTimeRemaining_ = 0.0f;

    float jumpBufferRemaining_ = 0.0f;

    glm::vec3 cameraDistance_ = glm::vec3(-12.0f, 8.0f, 0.0f);
    float cameraOrbitDistance_ = 18.0f;
    float cameraOrbitYaw_ = 0.0f;
    float cameraOrbitPitch_ = 0.0f;
    float cameraCollisionDistance_ = -1.0f;
    float cameraStickSensitivity_ = 120.0f; // Grad pro Sekunde bei vollem Stickausschlag

    // Bewegungstuning. Wie schnell die Schrittanimation dazu laeuft, steht im
    // Animationsblatt (groundSpeed je Clip), nicht mehr hier.
    float movementSpeed_ = 5.0f;
    float groundAcceleration_ = 28.0f;
    float groundDeceleration_ = 40.0f;
    float airControlAcceleration_ = 8.0f;
    float airDeceleration_ = 1.5f;
    float sprintMultiplier_ = 1.8f;
    float crouchMultiplier_ = 0.45f;
};


#endif //GAME_ENGINE_PLAYER_H
