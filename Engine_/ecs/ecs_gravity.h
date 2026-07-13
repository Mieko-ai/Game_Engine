//
// Created by Konstantin on 19.05.2026.
//

#ifndef GAME_ENGINE_ECS_PHYSIKS_H
#define GAME_ENGINE_ECS_PHYSIKS_H

#include <flecs.h>
#include "core/ME_Plugin.h"
class ecs_gravity : public ME_Plugin{
public:
    void onRegister(flecs::world &world) override;
};


#endif //GAME_ENGINE_ECS_PHYSIKS_H
