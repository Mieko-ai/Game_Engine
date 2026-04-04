//
// Created by Konstantin on 23.11.2025.
//

#ifndef GAME_ENVIROMENT_NEW2DTEXTWORLD_H
#define GAME_ENVIROMENT_NEW2DTEXTWORLD_H
#include <memory>
#include <world/WorldBase.h>
#include "../Player.h"


class New2DTextWorld : public WorldBase{
public:
    New2DTextWorld(Window &window);

    ~New2DTextWorld() override = default;
    void setUpWorld() override;

    void updateHealthPointEntities();

    void update(float deltaTime) override;
    void render(double deltaTime) override;
private:




    void changeTarget();







    bool isColliderCollidingWithWorldAtPosition(
        const glm::vec3 & testPositionColliderOwner,
        const CollisionBody &selfCollider,
        EcsDatenbank &world,
        Entity selfEntityId
    );





    std::unique_ptr<Player> player;

    glm::vec3 previousPlayerPosition = glm::vec3(0.0f);

    std::vector<Entity> entities;
    const float range = 50.f;
};


#endif //GAME_ENVIROMENT_NEW2DTEXTWORLD_H
