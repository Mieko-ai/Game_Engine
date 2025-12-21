//
// Created by Konstantin on 06.12.2025.
//

#ifndef GAME_ENVIROMENT_PLAYER_H
#define GAME_ENVIROMENT_PLAYER_H
#include <memory>

#include "Abilities.h"
#include "ecs/Ecs_Datenbank.h"
#include "ecs/EntityManager.h"
#include "Resource Manager/InputManager.h"


static bool input = true;

class Player {
public:
    Player(ecs::Ecs_Datenbank &ecs_datenbank, glm::vec3 pos);
    void update(float deltaTime, InputManager &inputManager);

    Entity *player_entity_ptr();

    Entity player_entity() const;


    Entity & taget_entiy();

    void set_taget_entiy(Entity taget_entiy);


private:
    Entity playerEntity;
    ecs::Ecs_Datenbank *world;


    glm::vec3 jumpforce = glm::vec3(0, 50, 0);

    Entity tagetEntiy;

    std::vector<std::unique_ptr<Abilities>> abilities;




};


#endif //GAME_ENVIROMENT_PLAYER_H