//
// Created by Konstantin on 03.10.2025.

#include "ecs/EntityData.h"

namespace ecs {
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
    void EntityData::addForce(Entity e, const glm::vec3 &f) {

        if (auto* rb = rigidbodies.try_get(e, "1")) rb->forceAccum += f;

    }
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
