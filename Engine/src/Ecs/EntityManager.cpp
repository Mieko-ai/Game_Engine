//
// Created by Konstantin on 03.09.2025.
//
#include "EntityManager.h"

Entity EntityManager::createEntity() {
    Entity id;
    if (!freeEntities.empty()) {
        id = freeEntities.back();
        freeEntities.pop_back();
        if (id < aliveEntities.size()) {
            aliveEntities[id] = true;
        }
    } else {
        id = nextEntityId++;
        aliveEntities.push_back(true);
    }

    ++activeEntityCount;
    return id;
}


Entity EntityManager::entityCount() const{
    return activeEntityCount;
}

Entity EntityManager::maxEntityId() const {
    return nextEntityId;
}

bool EntityManager::isAlive(Entity entity) const {
    return entity < aliveEntities.size() && aliveEntities[entity];
}

void EntityManager::destroyEntity(Entity entity) {
    if (entity >= aliveEntities.size()) {
        return;
    }

    if (!aliveEntities[entity]) {
        return;
    }


    aliveEntities[entity] = false;
    freeEntities.push_back(entity);
    if (activeEntityCount > 0) {
        --activeEntityCount;
    }
}

void EntityManager::clear() {
    nextEntityId = 0;
    freeEntities.clear();
    aliveEntities.clear();
    activeEntityCount = 0;
}

