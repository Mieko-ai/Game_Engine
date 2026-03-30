//
// Created by Konstantin on 06.12.2025.
//

#ifndef GAME_ENVIROMENT_PLAYER_H
#define GAME_ENVIROMENT_PLAYER_H
#include <memory>

#include "Abilities.h"
#include "ecs/EcsDatenbank.h"
#include "Resources/InputManager.h"


static bool input = true;

class Player {
public:
    Player(ecs::EcsDatenbank &ecs_datenbank, glm::vec3 pos, Camera &camera);

    Player(EcsDatenbank &ecs_datenbank, Entity entity, Camera &camera);




    void update(float deltaTime, InputManager &inputManager);

    Entity *player_entity_ptr();

    Entity player_entity() const;


    Entity & taget_entiy();

    void set_taget_entiy(Entity taget_entiy);

    void renderPlayer(double delta_time);

    const std::vector<std::unique_ptr<Abilities>>& abilities() const;

private:
    Entity playerEntity;
    ecs::EcsDatenbank &world;


    glm::vec3 jumpforce = glm::vec3(0, 50, 0);

    Entity tagetEntiy;

    std::vector<std::unique_ptr<Abilities>> abilities_;

    bool jumpButtonWasHeld = false;
};


#endif //GAME_ENVIROMENT_PLAYER_H