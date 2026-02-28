#ifndef ENTITYMANAGER_H
#define ENTITYMANAGER_H

#include <cstdint>
#include <limits>
#include <vector>

using Entity = uint64_t;
inline constexpr uint32_t kInvalidEntity = std::numeric_limits<uint32_t>::max();

using DataID = uint32_t;

class EntityManager {
public:
    Entity createEntity();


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
