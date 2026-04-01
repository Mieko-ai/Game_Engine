//
// Created by Konstantin on 31.03.2026.
//

#include "BehaviorSystem.h"

void BehaviorSystem::update(EcsDatenbank &ecs, float deltaTime) {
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

void BehaviorSystem::updatePatrol(Entity entity, PatrolBehavior &behavior, EcsDatenbank &ecs, float deltaTime) {
    // TODO
}

void BehaviorSystem::updateChase(Entity entity, ChaseBehavior &behavior, EcsDatenbank &ecs, float deltaTime) {
    // TODO
}

void BehaviorSystem::updateFollowPoint(Entity entity, FollowPointBehaviour &behavior, EcsDatenbank &ecs, float deltaTime) {
    // TODO
}

void BehaviorSystem::updateInteractable(Entity entity, InteractableBehavior &behavior, EcsDatenbank &ecs, float deltaTime) {
    // TODO
}

void BehaviorSystem::updateEventListener(Entity entity, EventListenerBehavior &behavior, EcsDatenbank &ecs, float deltaTime) {
    // TODO
}