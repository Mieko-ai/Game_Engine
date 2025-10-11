//
// Created by Konstantin on 03.09.2025.
//
#include "ecs/EntityManager.h"

Entity EntityManager::createEntity() {
    return nextEntityId++;
}

Entity EntityManager::createDataEntity() {
    return nextEntityDataId++;
}


Entity EntityManager::entityCount() const{
    return nextEntityId;
}

