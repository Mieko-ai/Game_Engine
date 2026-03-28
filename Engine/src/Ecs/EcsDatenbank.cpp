#include "ecs/EcsDatenbank.h"
#include "Physiks/CollisionDetector.h"

namespace ecs {
    void EcsDatenbank::removeEntity(Entity e) {
       // auto lock = lockForWrite();
        group.remove(e);
        nameTag.remove(e);
        transforms.remove(e);
        rigidbodies.remove(e);
        useTextures.remove(e);
        animation.remove(e);
      //  animation_old.remove(e);
        colors.remove(e);
        mesh_key.remove(e);
        mesh_handle.remove(e);
        shader_key.remove(e);
        //texture_handle.remove(e);
        colliders.remove(e);
        entityManager.destroyEntity(e);

    }

    void EcsDatenbank::destroyEntity(Entity entityToDestroy) {
        removeEntityFrom(entityToDestroy,
                         group,
                         nameTag,
                         transforms,
                         rigidbodies,
                         useTextures,
                         animation,
             //            animation_old,
                         colors,
                         mesh_key,
                         mesh_handle,
                         shader_key,
                         //texture_handle,
                         colliders
        );
        entityManager.destroyEntity(entityToDestroy);

    }
    void EcsDatenbank::duplicateEntity(Entity entityID, Entity duplicateOf) {
        duplicate(entityID, duplicateOf,
                  group,
                  nameTag,
                  transforms,
                  rigidbodies,
                  useTextures,
                  animation,
         //         animation_old,
                  colors,
                  mesh_key,
                  shader_key,
                  //texture_handle,
                  colliders
        );

    }

    bool EcsDatenbank::collidesNow(Entity a, Entity b) {
        if (!colliders.has(a) || !colliders.has(b))   return false;
        if (!transforms.has(a) || !transforms.has(b)) return false;

        const CollisionBody &ca = colliders.get(a);
        const CollisionBody &cb = colliders.get(b);
        if ((ca.mask & cb.layer) == 0 || (cb.mask & ca.layer) == 0) return false;

        CollisionEvent event;
        return ColliderLogic::checkCollision(a, b, *this, event);
    }

    bool EcsDatenbank::collides(Entity a, Entity b) {
        Entity lo = std::min(a, b);
        Entity hi = std::max(a, b);
        return collisionPairSet.count((uint64_t)lo << 32 | (uint64_t)hi) > 0;
    }

    bool EcsDatenbank::collidesWithAny(Entity a) {
        return collidingEntities.count(a) > 0;
    }

    void EcsDatenbank::addForce(Entity e, const glm::vec3 &f) {
        if (auto* rb = rigidbodies.try_get(e, "1")) rb->forceAccum += f;
    }
    //
    // void EntityData::assignMesh(Entity entityId, const MeshKey& meshKey) {
    //     // 1) Dedup: Hole/erzeuge Handle für MeshKey
    //     Handle meshHandle = meshPool.acquire(meshKey);
    //
    //     // 2) Entity -> Handle setzen (insert_or_assign: neu oder überschreiben)
    //     meshHandles.insert_or_assign(entityId, MeshHandle{ meshHandle });
    // }
    //
    // void EntityData::removeMesh(Entity entityId) {
    //     if (!meshHandles.has(entityId)) return;
    //     Handle meshHandle = meshHandles.get(entityId).value;
    //
    //     // 1) Entity verliert den Handle
    //     meshHandles.remove(entityId);
    //
    //     // 2) Refcount senken; ggf. MeshKey im Pool löschen
    //     meshPool.release(meshHandle);
    // }
    //
    // void EntityData::assignShader(Entity entityId, const std::string& shaderKey) {
    //     Handle shaderHandle = shaderPool.acquire(shaderKey);
    //     shaderHandles.insert_or_assign(entityId, ShaderHandle{ shaderHandle });
    // }
    //

    //
    //
    //
    // void EntityData::removeShader(Entity entityId) {
    //     if (!shaderHandles.has(entityId)) return;
    //     Handle shaderHandle = shaderHandles.get(entityId).value;
    //     shaderHandles.remove(entityId);
    //     shaderPool.release(shaderHandle);
    // }


} // namespace Ecs
