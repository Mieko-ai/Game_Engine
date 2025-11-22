#ifndef ENTITYMANAGER_H
#define ENTITYMANAGER_H

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include "SparseSet.h"

using Entity = uint64_t;
using DataID = uint32_t;

class EntityManager {
public:
    Entity createEntity();
    DataID createEntitie();


    void destroyEntity(Entity entity);
    void clear();

    Entity entityCount() const;
    bool isAlive(Entity entity) const;


private:
    Entity nextEntityId = 0;
    std::vector<Entity> freeEntities;
    std::vector<bool> aliveEntities;
    Entity activeEntityCount = 0;

};

#endif // ENTITYMANAGER_H
