//
// Created by Konstantin on 31.03.2026.
//

#pragma once
#include "Ecs/EcsComponents.h"
#include "Ecs/EcsDatenbank.h"

using namespace ecs;

class BehaviorSystem {
public:
    void update(EcsDatenbank &ecs, float deltaTime);

private:
    void updatePatrol      (Entity entity, PatrolBehavior       &behavior, EcsDatenbank &ecs, float deltaTime);
    void updateChase       (Entity entity, ChaseBehavior        &behavior, EcsDatenbank &ecs, float deltaTime);
    void updateFollowPoint (Entity entity, FollowPointBehaviour &behavior, EcsDatenbank &ecs, float deltaTime);
    void updateInteractable(Entity entity, InteractableBehavior &behavior, EcsDatenbank &ecs, float deltaTime);
    void updateEventListener(Entity entity, EventListenerBehavior &behavior, EcsDatenbank &ecs, float deltaTime);
};