#ifndef ENTITYMANAGER_H
#define ENTITYMANAGER_H

#include <cstdint>

using Entity = uint32_t;

class EntityManager {
public:
    Entity createEntity();
    Entity createDataEntity();
    Entity distroyDataEntity(Entity entity);

    void destroyEntity(Entity entity);
    void clear();

    Entity entityCount() const;

private:
    Entity nextEntityId = 0;
    Entity nextEntityDataId = 0;
};

#endif // ENTITYMANAGER_H
