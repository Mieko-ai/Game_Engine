//
// Created by Konstantin on 06.12.2025.
//

#ifndef GAME_ENVIROMENT_GRABBLINGHOOK_H
#define GAME_ENVIROMENT_GRABBLINGHOOK_H
#include "Abilities.h"
#include "ecs/Ecs_Datenbank.h"
#include "ecs/EntityManager.h"
#include "ecs/SparseSet.h"

struct GrappleState {
    bool isGrappleActive = false;
    glm::vec3 grappleVel = glm::vec3(0.0f);
    glm::vec3 grapplePos = glm::vec3(0.0f);
};


class GrabblingHook : public Abilities{
public:
    GrabblingHook(Entity& playerRef, Entity& targetRef, ecs::Ecs_Datenbank &ecs_datenbank)
        : player(&playerRef), targetEntity(&targetRef), ecs_datenbank_(&ecs_datenbank)
    {}
    void grappleLogic();
    void useAbility() override;
    void updateAbility(float deltaTime) override;

private:
    Entity* targetEntity;
    Entity* player;
    ecs::Ecs_Datenbank* ecs_datenbank_;
    GrappleState playerGrapple;

    bool isPLayerAttached = false;


    float restLength = 5; // beim Aufprall gespeichert
    float stiffness = 80.0f; // wie stark die Feder zieht (Hook Stärke)
    float dampingFactor = 8.0f; // wie stark “Geschwindigkeit entlang des Seils” gedämpft wird


};


#endif //GAME_ENVIROMENT_GRABBLINGHOOK_H