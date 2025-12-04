#include "ecs/Ecs_Datenbank.h"

namespace ecs {
    void Ecs_Datenbank::addForce(Entity e, const glm::vec3 &f) {
        if (auto* rb = rigidbodies.try_get(e, "1")) rb->forceAccum += f;
    }

    void Ecs_Datenbank::removeEntity(Entity e) {
        auto lock = lockForWrite();
        names.remove(e);
        transforms.remove(e);
        rigidbodies.remove(e);
        useTextures.remove(e);
        animations.remove(e);
        animation_states.remove(e);
        colors.remove(e);
        mesh_key.remove(e);
        shader_key.remove(e);
        texture_handle.remove(e);
        colliders.remove(e);
        entityManager.destroyEntity(e);

    }
    void Ecs_Datenbank::destroyEntity(Entity entityToDestroy) {
        removeEntityFrom(entityToDestroy,
        names,
        transforms,
        rigidbodies,
        useTextures,
        animations,
        animation_states,
        colors,
        mesh_key,
        shader_key,
        texture_handle,
        colliders
        );
        entityManager.destroyEntity(entityToDestroy);

    }

    void Ecs_Datenbank::duplicateEntity(Entity entityID, Entity duplicateOf) {
        duplicate(entityID, duplicateOf,
        names,
        transforms,
        rigidbodies,
        useTextures,
        animations,
        animation_states,
        colors,
        mesh_key,
        shader_key,
        texture_handle,
        colliders
        );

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


} // namespace ecs
