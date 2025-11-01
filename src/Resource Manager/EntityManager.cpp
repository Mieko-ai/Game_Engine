//
// Created by Konstantin on 03.09.2025.
//
#include "../../include/Resource Manager/EntityManager.h"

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

DataID EntityManager::createORGetDataEntity(const std::string& name) {
    // Prüfen, ob der Name bereits existiert
    auto found = names.find(name);
    if (found != names.end()) {
        // Bereits vorhanden → vorhandene DataID zurückgeben
        return found->second;
    }

    // Neu anlegen → ID hochzählen und speichern
    nextEntityDataId++;
    names.emplace(name, nextEntityDataId);
    return nextEntityDataId;
}

Entity EntityManager::distroyDataEntity(Entity entitDy) {
    const DataID dataId = static_cast<DataID>(entitDy);
    for (auto it = names.begin(); it != names.end(); ++it) {
        if (it->second == dataId) {
            names.erase(it);
            break;
        }
    }
    return entitDy;
}


Entity EntityManager::entityCount() const{
    return activeEntityCount;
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
    nextEntityDataId = 0;
    names.clear();
    freeEntities.clear();
    aliveEntities.clear();
    activeEntityCount = 0;
}

