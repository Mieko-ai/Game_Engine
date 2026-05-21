//
// Created by Konstantin on 18.05.2026.
//

#ifndef GAME_ENGINE_ECS_RENDERSNAPSHOT_H
#define GAME_ENGINE_ECS_RENDERSNAPSHOT_H
#include "../core/ME_Plugin.h" //Todo Include

namespace update {
    class ecs_rendersnapshot :ME_Plugin{
    public:
        ecs_rendersnapshot();
        void onRegister(flecs::world &world) override;
    };
} // update

#endif //GAME_ENGINE_ECS_RENDERSNAPSHOT_H
