//
// Created by Konstantin on 27.07.2026.
//

#ifndef GAME_ENGINE_ECS_MOVEMENT_H
#define GAME_ENGINE_ECS_MOVEMENT_H
#include "core/ME_Plugin.h"


class ecs_movement : public ME_Plugin{
    public:
    void onRegister(flecs::world &world) override;
};


#endif //GAME_ENGINE_ECS_MOVEMENT_H
