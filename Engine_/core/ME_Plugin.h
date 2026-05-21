//
// Created by Konstantin on 18.05.2026.
//

#ifndef GAME_ENGINE_MEPLUGIN_H
#define GAME_ENGINE_MEPLUGIN_H

#include <flecs.h>

class ME_Plugin {
public:
    virtual void onRegister(flecs::world& world) = 0;
    virtual ~ME_Plugin() = default;
};
#endif //GAME_ENGINE_MEPLUGIN_H
