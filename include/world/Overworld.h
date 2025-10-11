//
// Created by Konstantin on 11.09.2025.
//

#ifndef GAME_ENVIROMENT_OVERWORLD_H
#define GAME_ENVIROMENT_OVERWORLD_H
#include "WorldBase.h"
#include "core/Shader.h"
#include "ecs/Camera.h"
#include "ecs/EntityData.h"
#include "ecs/WorldEntitie.h"
#include "ecs/EntityManager.h"

class Overworld : public WorldBase {
    public:
    Overworld(WorldEntitie &world, EntityData& entity_data, EntityManager &entity_manager, Window *window);

    ~Overworld() override;

    void loadWorld() override; // EXAKT gleiche Signatur wie in WorldBase

    bool rollVeryRareEvent();

    glm::vec2 randomPositionAround(const glm::vec2& center, float radius);

    void update(float deltaTime) override;


private:

    EntityManager &Overworld_entity_manager;
    int createEntityOverworld(std::string name, glm::vec3 position);
    int player;
    int entitiesCount = 0;
};


#endif //GAME_ENVIROMENT_OVERWORLD_H