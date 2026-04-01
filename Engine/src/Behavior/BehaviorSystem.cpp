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
    if (behavior.waypoints.empty()) return;
    if (!ecs.transforms.has(entity)) return;

    Transformation& transformation = ecs.transforms.get(entity);

    // Warten am Wegpunkt
    if (behavior.waitTimer > 0.0f) {
        behavior.waitTimer -= deltaTime;
        return;
    }

    glm::vec2 target   = behavior.waypoints[behavior.currentIndex];
    glm::vec2 toTarget = target - glm::vec2(transformation.position.x, transformation.position.y);
    float distance     = glm::length(toTarget);

    if (distance < 0.1f) {
        // Wegpunkt erreicht → Timer starten
        behavior.waitTimer = behavior.waitTime;

        int nextIndex = behavior.currentIndex + behavior.direction;

        if (nextIndex >= (int)behavior.waypoints.size() || nextIndex < 0) {
            if (behavior.loop) {
                behavior.direction    *= -1;
                behavior.currentIndex += behavior.direction;
            }
            // loop = false → stehen bleiben
        } else {
            behavior.currentIndex = nextIndex;
        }
    } else {
        // Richtung berechnen & bewegen
        glm::vec2 dir = glm::normalize(toTarget);
        transformation.position.x += dir.x * behavior.speed * deltaTime;
        transformation.position.y += dir.y * behavior.speed * deltaTime;
    }

}

void updateChase(Entity entity, ChaseBehavior &behavior, EcsDatenbank &ecs, float deltaTime) {
    if (!ecs.transforms.has(entity)) return;
    if (!ecs.transforms.has(behavior.targetEntity)) return;

    Transformation& transformation  = ecs.transforms.get(entity);
    Transformation& playerTransform = ecs.transforms.get(behavior.targetEntity);

    glm::vec2 myPos     = glm::vec2(transformation.position.x,  transformation.position.y);
    glm::vec2 playerPos = glm::vec2(playerTransform.position.x, playerTransform.position.y);

    glm::vec2 toPlayer = playerPos - myPos;
    float distance     = glm::length(toPlayer);

    if (distance > behavior.stopDistance && distance < behavior.range) {
        glm::vec2 dir = glm::normalize(toPlayer);
        transformation.position.x += dir.x * behavior.speed * deltaTime;
        transformation.position.y += dir.y * behavior.speed * deltaTime;
    }
}

void updateFollowPoint(Entity entity, FollowPointBehaviour &behavior, EcsDatenbank &ecs, float deltaTime) {
    ecs.transforms.get(entity).position = lerp(
        ecs.transforms.get(entity).position,
        behavior.chasePoint,
        5.0f * deltaTime
    );}

void updateInteractable(Entity entity, InteractableBehavior &behavior, EcsDatenbank &ecs, float deltaTime) {
    // TODO
}

void updateEventListener(Entity entity, EventListenerBehavior &behavior, EcsDatenbank &ecs, float deltaTime) {
    // TODO
}