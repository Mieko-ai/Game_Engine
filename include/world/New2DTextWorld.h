//
// Created by Konstantin on 23.11.2025.
//

#ifndef GAME_ENVIROMENT_NEW2DTEXTWORLD_H
#define GAME_ENVIROMENT_NEW2DTEXTWORLD_H
#include "WorldBase.h"


class New2DTextWorld : public WorldBase{
public:
    New2DTextWorld(World_Entities &world, Loaderloop &loader, Window *window);

    ~New2DTextWorld() override = default;

    void update(float deltaTime) override;

    void playerMovement();

private:
    static constexpr ecs::Entity kInvalidEntity = std::numeric_limits<ecs::Entity>::max();

    ecs::Entity player = kInvalidEntity;
    glm::vec2 randomPositionAround(const glm::vec2 &center, float radius);
};


#endif //GAME_ENVIROMENT_NEW2DTEXTWORLD_H