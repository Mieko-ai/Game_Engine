//
// Created by Konstantin on 31.03.2026.
//

#include "BehaviorSystem.h"
#include "core/MathComponents.h"

void updateBehaviour(EcsDatenbank &ecs, float deltaTime) {
    for (Entity entity : ecs.behaviors.entities()) {
        BehaviorComponent &bc = ecs.behaviors.get(entity);

        switch (bc.type) {
            case BehaviorType::Patrol:
                updatePatrol(entity, std::get<PatrolBehavior>(bc.data), ecs, deltaTime);
                break;
            case BehaviorType::Chase:
                updateChase(entity, std::get<ChaseBehavior>(bc.data), ecs, deltaTime);
                break;
            case BehaviorType::FollowPoint:
                updateFollowPoint(entity, std::get<FollowPointBehaviour>(bc.data), ecs, deltaTime);
                break;
            case BehaviorType::Interactable:
                updateInteractable(entity, std::get<InteractableBehavior>(bc.data), ecs, deltaTime);
                break;
            case BehaviorType::EventListener:
                updateEventListener(entity, std::get<EventListenerBehavior>(bc.data), ecs, deltaTime);
                break;
            case BehaviorType::None:
                break;
        }
    }
}

void updatePatrol(Entity entity, PatrolBehavior &behavior, EcsDatenbank &ecs, float deltaTime) {
    // TODO
}

void updateChase(Entity entity, ChaseBehavior &behavior, EcsDatenbank &ecs, float deltaTime) {
    // TODO
    //group = "player"
    // punkt abstand zu plazer = distnace;
}

void updateFollowPoint(Entity entity, FollowPointBehaviour &behavior, EcsDatenbank &ecs, float deltaTime) {
    ecs.transforms.get(entity).position = lerp(
        ecs.transforms.get(entity).position,
        behavior.chasePoint,
        5.0f * deltaTime
    );
}


void updateInteractable(Entity entity, InteractableBehavior &behavior, EcsDatenbank &ecs, float deltaTime) {
    // TODO
}

void updateEventListener(Entity entity, EventListenerBehavior &behavior, EcsDatenbank &ecs, float deltaTime) {
    // TODO
}