//
// Created by Konstantin on 23.11.2025.
//

#ifndef GAME_ENVIROMENT_NEW2DTEXTWORLD_H
#define GAME_ENVIROMENT_NEW2DTEXTWORLD_H
#include <memory>
#include <world/WorldBase.h>
#include "Player.h"


class New2DTextWorld : public WorldBase{
public:
    New2DTextWorld(Window &window);

    ~New2DTextWorld() override = default;
    void setUpWorld() override;
private:
    int segmenteBerechenen(glm::vec3 start_point, glm::vec3 end_point);

    void cubicBezierDrawPoints(glm::vec3 startPoint, glm::vec3 endPoint);

    void update(float deltaTime) override;
    void render(double deltaTime) override;

    void grabblingHookLineTest();


    void changeTarget();

    void playerMovement(float deltatime);





    bool isColliderCollidingWithWorldAtPosition(
        const glm::vec3 & testPositionColliderOwner,
        const CollisionBody &selfCollider,
        EcsDatenbank &world,
        Entity selfEntityId
    );

    void updateGrapple(float deltaTime);

    void DistanzConstraint();

    void checkCollisionHere();

    void grappleLogic();

    glm::vec3 calculateJumpVelocity(const glm::vec3& startPos,
                                    const glm::vec3& endPos,
                                    float trajectoryHeight,
                                    float gravity);



    std::unique_ptr<Player> player;
    bool isPLayerAttached = false;
    glm::vec3 AttachedDir;

    glm::vec3 previousPlayerPosition = glm::vec3(0.0f);

    std::vector<Entity> entities;

};


#endif //GAME_ENVIROMENT_NEW2DTEXTWORLD_H
