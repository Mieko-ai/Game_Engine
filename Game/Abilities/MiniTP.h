//
// Created by Konstantin on 03.04.2026.
//

#ifndef GAME_ENGINE_MINITP_H
#define GAME_ENGINE_MINITP_H
#include "Abilities.h"
#include "../SimpleTimer.h"


class MiniTP : public Abilities{
public:
    MiniTP(Entity& playerRef, ecs::EcsDatenbank &ecs_datenbank);

    ~MiniTP() override = default;

    void useAbility();

    void updateAbility(float deltaTime, RenderSnapshot &renderSnapShot) override;

    void build_render_data(float deltaTime) override;

    void setInputDirection(glm::vec2 direction);

private:
    Entity * player;
    ecs::EcsDatenbank * ecs_datenbank_;
    glm::vec2 direction;

    const float distance = 2;
    const float offSeconds = 1;
    const float offGravity = 0.15f;

    SimpleTimer cooldownTimer;   // verhindert erneutes Auslösen
    SimpleTimer animTimer;       // wie lange isAbilityActive = true bleibt
    SimpleTimer offGravityTimer;
    bool gravityDisabled = false;

    const float animSeconds = 0.3f; // isAbilityActive-Dauer (blockiert Player-Animationen)
};
#endif //GAME_ENGINE_MINITP_H
