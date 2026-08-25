//
// Created by Konstantin on 03.04.2026.
//

#ifndef GAME_ENGINE_DASH_H
#define GAME_ENGINE_DASH_H
#include "Abilities.h"
#include "../SimpleTimer.h"


namespace ecs {
    class EcsDatenbank;
}

class Dash : public Abilities {
public:
    Dash(Entity &playerRef, ecs::EcsDatenbank &ecs_datenbank);

    ~Dash() override = default;

    void useAbility() override;

    void updateAbility(float deltaTime, RenderSnapshot &renderSnapShot) override;

    void build_render_data(float deltaTime) override;

    void setDirection(glm::vec3 dir);

private:
    Entity *player;
    ecs::EcsDatenbank *ecs_datenbank_;

    SimpleTimer accelerationTime;
    SimpleTimer reactiveTimer;
    const float reactivate = 0.7;

    glm::vec3 dashDirection{1.f, 0.f, 0.f};
    float elapsed = 0.1f;

    const float dashSpeed = 35.f;
    const float accelerationSeconds = 0.3f;

    Entity attackboxEntity = kInvalidEntity;

    void spawnAttackbox();
    void destroyAttackbox();
};


#endif //GAME_ENGINE_DASH_H