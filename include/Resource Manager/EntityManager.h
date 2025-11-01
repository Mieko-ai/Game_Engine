#ifndef ENTITYMANAGER_H
#define ENTITYMANAGER_H

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include "../ecs/SparseSet.h"

using Entity = uint32_t;
using DataID = uint16_t;

class EntityManager {
public:
    Entity createEntity();
    DataID createORGetDataEntity(const std::string &name);
    Entity distroyDataEntity(Entity entitDy);

    void destroyEntity(Entity entity);
    void clear();

    Entity entityCount() const;

private:
    Entity nextEntityId = 0;
    std::unordered_map<std::string, DataID> names;
    DataID nextEntityDataId = 0;
    std::vector<Entity> freeEntities;
    std::vector<bool> aliveEntities;
    Entity activeEntityCount = 0;
};

#endif // ENTITYMANAGER_H
