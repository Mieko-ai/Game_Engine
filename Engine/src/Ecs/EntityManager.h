#ifndef ENTITYMANAGER_H
#define ENTITYMANAGER_H

#include <cstdint>
#include <limits>
#include <vector>

using Entity = uint32_t;
inline constexpr Entity kInvalidEntity = std::numeric_limits<Entity>::max();


class EntityManager {
public:
    Entity createEntity();


    void destroyEntity(Entity entity);
    void clear();

    Entity entityCount() const;
    Entity maxEntityId() const; // höchste je vergebene ID + 1 (für Render-Loops)
    bool isAlive(Entity entity) const;


private:
    Entity nextEntityId = 0;
    std::vector<Entity> freeEntities;
    std::vector<bool> aliveEntities;
    Entity activeEntityCount = 0;

};

#endif // ENTITYMANAGER_H
