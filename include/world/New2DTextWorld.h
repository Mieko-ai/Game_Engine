//
// Created by Konstantin on 23.11.2025.
//

#ifndef GAME_ENVIROMENT_NEW2DTEXTWORLD_H
#define GAME_ENVIROMENT_NEW2DTEXTWORLD_H
#include "WorldBase.h"
#include "../../Mods/Player.h"


class New2DTextWorld : public WorldBase{
public:
    New2DTextWorld(Ecs_Datenbank &world, Loaderloop &loader, Window *window);

    ~New2DTextWorld() override = default;

    void update(float deltaTime) override;

    void changeTarget();

    void playerMovement(float deltatime);

private:
    static constexpr ecs::Entity kInvalidEntity = std::numeric_limits<ecs::Entity>::max();


    bool isColliderCollidingWithWorldAtPosition(
        const glm::vec3 & testPositionColliderOwner,
        const Collider &selfCollider,
        Ecs_Datenbank &world,
        ecs::Entity selfEntityId
    );
//    ecs::Entity player = kInvalidEntity;
    glm::vec2 randomPositionAround(const glm::vec2 &center, float radius);

    void updateGrapple(float deltaTime);

    void DistanzConstraint();

    void checkCollisionHere();

    void grappleLogic();

    glm::vec3 calculateJumpVelocity(const glm::vec3& startPos,
                                    const glm::vec3& endPos,
                                    float trajectoryHeight,
                                    float gravity);



    Player player;
    bool isPLayerAttached = false;
    glm::vec3 AttachedDir;

    glm::vec3 previousPlayerPosition = glm::vec3(0.0f);

    std::vector<Entity> entities;

};


#endif //GAME_ENVIROMENT_NEW2DTEXTWORLD_H
