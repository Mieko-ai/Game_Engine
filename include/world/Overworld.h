//
// Created by Konstantin on 11.09.2025.
//

#ifndef GAME_ENVIROMENT_OVERWORLD_H
#define GAME_ENVIROMENT_OVERWORLD_H
#include <cstddef>

#include "WorldBase.h"
#include "core/Shader.h"
#include "../core/Camera.h"
#include "ecs/World_Entities.h"
#include "../Resource Manager/EntityManager.h"

class Overworld : public WorldBase {
    public:

    Overworld(World_Entities &world, Entity_Loader& loader, Window *window);
    ~Overworld() override;

    void loadWorld() override; // EXAKT gleiche Signatur wie in WorldBase

    bool rollVeryRareEvent();

    glm::vec2 randomPositionAround(const glm::vec2& center, float radius);


    void update(float deltaTime) override;


private:

    int createEntityOverworld(std::string name, glm::vec3 position);
    int player;
    int entitiesCount = 0;
    float spawnTimer_ = 0.0f;
    float spawnInterval_ = 1.0f;
    std::size_t maxAmbientEntities_ = 200;
};


#endif //GAME_ENVIROMENT_OVERWORLD_H