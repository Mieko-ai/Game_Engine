//
// Created by Konstantin on 11.09.2025.
//

#ifndef GAME_ENVIROMENT_OVERWORLD_H
#define GAME_ENVIROMENT_OVERWORLD_H
#include "WorldBase.h"
#include "core/Shader.h"
#include "../core/Camera.h"
#include "ecs/World_Entities.h"
#include "../ecs/EntityManager.h"

#include <atomic>
#include <limits>

class Overworld : public WorldBase {
    public:

    Overworld(World_Entities &world, Loaderloop& loader, Window *window);
    ~Overworld() override;

    void loadWorld() override; // EXAKT gleiche Signatur wie in WorldBase

    bool rollVeryRareEvent();

    glm::vec2 randomPositionAround(const glm::vec2& center, float radius);


    void update(float deltaTime) override;

    void setForceMaxSpawnEnabled(bool enabled) { forceMaxSpawnEnabled = enabled; }

    void enqueueSpawnBurst(int burstCount);


private:
    static constexpr ecs::Entity kInvalidEntity = std::numeric_limits<ecs::Entity>::max();

    ecs::Entity player = kInvalidEntity;
    float spawnAccumulator = 0.0f;
    static constexpr float spawnIntervalSeconds = 0.25f;
    int maxSpawnsPerUpdate = 20;
    bool forceMaxSpawnEnabled = true;
    std::atomic<int> pendingSpawnBursts_{0};
};


#endif //GAME_ENVIROMENT_OVERWORLD_H
