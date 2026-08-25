//
// Created by Konstantin on 18.05.2026.
//

#include "ecs_rendersnapshot.h"
#include <resources/EcsComponents.h>
#include <algorithm>
#include <cstring>
#include <numeric>
#include <iostream>

namespace update {

    int MAX_BATCHES   = 64;
    int MAX_INSTANCES = 1024;


    // -------------------------------------------------------------------------

    static Instance3D toInstance3DMultiTex(const ecs::Transformation& t)
    {
        Instance3D inst{};
        inst.worldPosX = t.position.x;
        inst.worldPosY = t.position.y;
        inst.worldPosZ = t.position.z;
        inst.scaleX    = t.scale.x;
        inst.scaleY    = t.scale.y;
        inst.scaleZ    = t.scale.z;
        inst.quatX     = t.rotation.x;
        inst.quatY     = t.rotation.y;
        inst.quatZ     = t.rotation.z;
        inst.quatW     = t.rotation.w;
        inst.tintR = inst.tintG = inst.tintB = inst.tintA = 1.0f;
        inst.textureLayer = 0;
        inst.useTexture   = 1;
        return inst;
    }

    static Instance3D toInstance3D(const ecs::Transformation& t, const ecs::TextureComponent& tex)
    {
        Instance3D inst{};
        inst.worldPosX    = t.position.x;
        inst.worldPosY    = t.position.y;
        inst.worldPosZ    = t.position.z;
        inst.scaleX       = t.scale.x;
        inst.scaleY       = t.scale.y;
        inst.scaleZ       = t.scale.z;
        inst.quatX        = t.rotation.x;
        inst.quatY        = t.rotation.y;
        inst.quatZ        = t.rotation.z;
        inst.quatW        = t.rotation.w;
        inst.tintR = inst.tintG = inst.tintB = inst.tintA = 1.0f;
        inst.textureLayer = tex.baseLayer + tex.layerFromBase;
        inst.useTexture   = 1;
        return inst;
    }

    // -------------------------------------------------------------------------

    ecs_rendersnapshot::ecs_rendersnapshot(SnapshotBuilder<RenderSnapshot>& snapshotBuilder)
        : renderSnapShot(snapshotBuilder) {}

    void ecs_rendersnapshot::collect(flecs::iter& it)
    {
        while (it.next()) {
            auto shaderIDs  = it.field<ecs::ShaderId>(0);
            auto meshIDs    = it.field<MeshHandle>(1);
            auto textures   = it.field<ecs::TextureComponent>(2);
            auto transforms = it.field<ecs::Transformation>(3);

            for (auto i : it) {
                const MeshHandle handle = meshIDs[i];

                if (!MeshLibrary::isMeshReady(handle)) continue;
                const MeshID meshId = MeshLibrary::getMeshIDFromHandle(handle);

                scratch_.push_back(RenderEntry{
                    shaderIDs[i].value,
                    meshId,
                    textures[i].handle,
                    toInstance3D(transforms[i], textures[i])
                });
            }
        }
    }

    void ecs_rendersnapshot::collectMultiTexture()
    {
        if (!world_) return;
        world_->query<ecs::ShaderId, MeshHandle, ecs::MultiTextureComponent, ecs::Transformation>()
            .run([this](flecs::iter& it) {
                while (it.next()) {
                    auto shaderIDs  = it.field<ecs::ShaderId>(0);
                    auto meshIDs    = it.field<MeshHandle>(1);
                    auto multiTexes = it.field<ecs::MultiTextureComponent>(2);
                    auto transforms = it.field<ecs::Transformation>(3);

                    for (auto i : it) {
                        const MeshHandle handle = meshIDs[i];
                        if (!MeshLibrary::isMeshReady(handle)) continue;
                        const MeshID meshId = MeshLibrary::getMeshIDFromHandle(handle);

                        const ecs::MultiTextureComponent& mt = multiTexes[i];
                        if (mt.count <= 0) continue;

                        RenderEntry entry{};
                        entry.shader         = shaderIDs[i].value;
                        entry.mesh           = meshId;
                        entry.texture        = mt.handles[0];
                        entry.instance       = toInstance3DMultiTex(transforms[i]);
                        entry.layerMapCount  = mt.count;
                        for (int j = 0; j < mt.count; j++)
                            entry.layerMap[j] = TextureManager::getBaseLayerFromHandle(mt.handles[j]);
                        scratch_.push_back(entry);
                    }
                }
            });
    }

    void ecs_rendersnapshot::submitBatches(RenderSnapshot& snap)
    {
        const int total = static_cast<int>(scratch_.size());

        order_.resize(total);
        std::iota(order_.begin(), order_.end(), 0);
        std::sort(order_.begin(), order_.end(), [this](int a, int b) {
            return scratch_[a] < scratch_[b];
        });

        int base = 0;
        while (base < total) {
            const RenderEntry& key = scratch_[order_[base]];

            int end = base + 1;
            while (end < total
                   && scratch_[order_[end]].shader       == key.shader
                   && scratch_[order_[end]].mesh         == key.mesh
                   && scratch_[order_[end]].texture      == key.texture
                   && scratch_[order_[end]].layerMapCount == key.layerMapCount
                   && (key.layerMapCount == 0 ||
                       std::memcmp(scratch_[order_[end]].layerMap, key.layerMap,
                                   key.layerMapCount * sizeof(int)) == 0))
                ++end;

            const int offset = snap.instanceCount();
            for (int k = base; k < end; ++k)
                snap.addInstance() = scratch_[order_[k]].instance;

            snap.addBatch(key.shader, key.mesh, key.texture, 0, offset, end - base,
                          key.layerMapCount > 0 ? key.layerMap : nullptr, key.layerMapCount);
            base = end;
        }
    }

    // -------------------------------------------------------------------------

    void ecs_rendersnapshot::onRegister(flecs::world& world)
    {
        std::cout << "[ecs_rendersnapshot] onRegister\n";
        world_ = &world;
        for (int i = 0; i < 3; ++i) {
            renderSnapShot.getWriteBuffer().reserve(MAX_BATCHES, MAX_INSTANCES);
            renderSnapShot.publish();
        }

        world.system<ecs::ShaderId, MeshHandle, ecs::TextureComponent, ecs::Transformation>("RenderSystem")
            .kind(flecs::OnUpdate)
            .run([this](flecs::iter& it) {

                scratch_.clear();
                collect(it);
                collectMultiTexture();

                RenderSnapshot& snap = renderSnapShot.getWriteBuffer();
                snap.clear();
                submitBatches(snap);

                renderSnapShot.publish();
            });
    }

} // update