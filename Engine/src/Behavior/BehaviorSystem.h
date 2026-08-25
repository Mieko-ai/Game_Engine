//
// Created by Konstantin on 31.03.2026.
//

#pragma once
#include <functional>
#include <Ecs/EcsDatenbank.h>
#include "core/SimpleTimer.h"
#include "Ecs/EcsComponents.h"
#include "../../../Engine_/resources/InputManager.h"

using namespace ecs;

void updateBehaviour    (EcsDatenbank &ecs, InputManager &input, const std::function<void(std::string)> &onReload, float deltaTime);

void updatePatrol       (Entity entity, PatrolBehavior        &behavior, EcsDatenbank &ecs, float deltaTime);
void updateChase        (Entity entity, ChaseBehavior         &behavior, EcsDatenbank &ecs, float deltaTime);
void updateFollowPoint  (Entity entity, FollowPointBehaviour  &behavior, EcsDatenbank &ecs, float deltaTime);
void updateInteractable (Entity entity, InteractableBehavior  &behavior, EcsDatenbank &ecs, InputManager &input, const std::function<void(std::string)>&onReload, float deltaTime);
void updateEventListener(Entity entity, EventListenerBehavior &behavior, EcsDatenbank &ecs, float deltaTime);

inline std::unordered_map<Entity, SimpleTimer> chase_projektile_timer;
inline std::unordered_map<Entity, SimpleTimer> patrol_projektile_timer;


// Parent -> Children
inline std::unordered_map<Entity, std::vector<Entity>> parentToChildren;

// Child -> Parent
inline std::unordered_map<Entity, Entity> childToParent;

std::vector<Entity> &getChildren(Entity parent);
Entity getParentSafe(Entity child);
void addChild(Entity parent, Entity child);

// Muss beim World-Wechsel aufgerufen werden, da diese Maps globals sind
inline void clearBehaviorSystemState() {
    parentToChildren.clear();
    childToParent.clear();
    chase_projektile_timer.clear();
    patrol_projektile_timer.clear();
}