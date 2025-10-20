//
// Created by Konstantin on 03.09.2025.
//
#include "../../include/Resource Manager/EntityManager.h"

Entity EntityManager::createEntity() {
    return nextEntityId++;
}
DataID EntityManager::createORGetDataEntity(std::string& name) {
    // Prüfen, ob der Name bereits existiert
    auto found = names.find(name);
    if (found != names.end()) {
        // Bereits vorhanden → vorhandene DataID zurückgeben
        return found->second;
    }

    // Neu anlegen → ID hochzählen und speichern
    nextEntityDataId++;
    names[name] = nextEntityDataId;
    return nextEntityDataId;
}


Entity EntityManager::entityCount() const{
    return nextEntityId;
}

