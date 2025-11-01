#include "../../include/Resource Manager/EntityManager.h"

Entity EntityManager::createEntity() {
    return nextEntityId++;
}

DataID EntityManager::createORGetDataEntity(std::string& name) {
    if (auto found = names.find(name); found != names.end()) {
        return found->second;
    }

    DataID id = nextEntityDataId++;
    names.emplace(name, id);
    return id;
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

void EntityManager::destroyEntity(Entity /*entity*/) {
    // Aktuell keine Freiliste – Entities leben bis clear().
}

void EntityManager::clear() {
    nextEntityId = 0;
    nextEntityDataId = 0;
    names.clear();
}

Entity EntityManager::entityCount() const{
    return nextEntityId;
}
