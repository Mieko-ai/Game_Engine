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

    static Instance3D toModelInstance(const ecs::Transformation& t,
                                      const glm::vec4& tint,
                                      int textureLayer,
                                      TextureHandle texture,
                                      int paletteOffset,
                                      int paletteCount)
    {
        Instance3D inst{};
        inst.worldPosX = t.position.x;
        inst.worldPosY = t.position.y;
        inst.worldPosZ = t.position.z;
        inst.scaleX = t.scale.x;
        inst.scaleY = t.scale.y;
        inst.scaleZ = t.scale.z;
        inst.quatX = t.rotation.x;
        inst.quatY = t.rotation.y;
        inst.quatZ = t.rotation.z;
        inst.quatW = t.rotation.w;
        inst.tintR = tint.r;
        inst.tintG = tint.g;
        inst.tintB = tint.b;
        inst.tintA = tint.a;
        inst.textureLayer = textureLayer;
        inst.useTexture = texture >= 0 ? 1 : 0;
        inst.bonePaletteOffset = paletteOffset;
        inst.bonePaletteCount = paletteCount;
        return inst;
    }

    // -------------------------------------------------------------------------

    ecs_rendersnapshot::ecs_rendersnapshot(SnapshotBuilder<RenderSnapshot>& snapshotBuilder)
        : renderSnapShot(snapshotBuilder) {}

    void ecs_rendersnapshot::collect()
    {
        if (!world_) return;
        world_->query<ecs::ShaderId, MeshHandle, ecs::TextureComponent, ecs::Transformation>()
            .run([this](flecs::iter& it) {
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
            });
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

    void ecs_rendersnapshot::collectModels(RenderSnapshot& snap, float deltaTime)
    {
        if (!world_) return;
        world_->query<ecs::ShaderId, ecs::ModelComponent,
                      ecs::SkeletalAnimationComponent, ecs::Transformation>()
            .run([this, &snap, deltaTime](flecs::iter& it) {
                while (it.next()) {
                    auto models = it.field<ecs::ModelComponent>(1);
                    auto animations = it.field<ecs::SkeletalAnimationComponent>(2);
                    auto transforms = it.field<ecs::Transformation>(3);

                    for (auto i : it) {
                        std::shared_ptr<const ModelAsset> model =
                            ModelLibrary::getReadyModel(models[i].handle);
                        if (!model) continue;

                        ecs::SkeletalAnimationComponent& animation = animations[i];
                        animation.timeSeconds += deltaTime * animation.playbackSpeed;

                        // TODO: Animationstakt und Posepalette bleiben Update-Thread-Daten.
                        // Falls die Poseberechnung in ein eigenes ECS-System wandert,
                        // muss es vor dem RenderSnapshot-System laufen.
                        ModelLibrary::evaluateGlobalPose(*model, animation.clip,
                            animation.timeSeconds, animation.loop, modelPoseScratch_);

                        paletteOffsets_.resize(model->skins.size());
                        for (size_t skinIndex = 0; skinIndex < model->skins.size(); ++skinIndex) {
                            const ModelSkin& skin = model->skins[skinIndex];
                            paletteOffsets_[skinIndex] = snap.boneMatrixCount();
                            for (size_t jointIndex = 0; jointIndex < skin.jointNodes.size(); ++jointIndex) {
                                const uint32_t node = skin.jointNodes[jointIndex];
                                if (node >= modelPoseScratch_.globalMatrices.size()) continue;
                                const glm::mat4 inverseBind = jointIndex < skin.inverseBindMatrices.size()
                                    ? skin.inverseBindMatrices[jointIndex]
                                    : glm::mat4(1.0f);
                                snap.addBoneMatrix(modelPoseScratch_.globalMatrices[node] * inverseBind);
                            }
                        }
                        nodePaletteOffsets_.assign(model->nodes.size(), -1);

                        for (const ModelPart& part : model->parts) {
                            if (part.mesh == kInvalidMesh) continue;
                            int paletteOffset = 0;
                            int paletteCount = 0;
                            if (part.skin >= 0 && static_cast<size_t>(part.skin) < model->skins.size()) {
                                paletteOffset = paletteOffsets_[static_cast<size_t>(part.skin)];
                                paletteCount = static_cast<int>(model->skins[static_cast<size_t>(part.skin)].jointNodes.size());
                            } else if (part.node >= 0 &&
                                       static_cast<size_t>(part.node) < modelPoseScratch_.globalMatrices.size()) {
                                int& nodeOffset = nodePaletteOffsets_[static_cast<size_t>(part.node)];
                                if (nodeOffset < 0)
                                    nodeOffset = snap.addBoneMatrix(
                                        modelPoseScratch_.globalMatrices[static_cast<size_t>(part.node)]);
                                paletteOffset = nodeOffset;
                                paletteCount = 1;
                            }
                            const int textureLayer = part.texture >= 0 && TextureManager::isTextureReady(part.texture)
                                ? TextureManager::getBaseLayerFromHandle(part.texture)
                                : 0;
                            RenderEntry entry{};
                            entry.shader = ShaderType::SKINNED_ENTITY_SHADER;
                            entry.mesh = part.mesh;
                            entry.texture = part.texture;
                            entry.renderState.alphaMode = part.alphaMode == ModelAlphaMode::Mask
                                ? RenderAlphaMode::Mask
                                : (part.alphaMode == ModelAlphaMode::Blend
                                    ? RenderAlphaMode::Blend : RenderAlphaMode::Opaque);
                            entry.renderState.alphaCutoff = part.alphaCutoff;
                            entry.renderState.doubleSided = part.doubleSided;
                            entry.renderState.outline = part.outline;
                            entry.instance = toModelInstance(transforms[i], part.baseColor,
                                textureLayer, part.texture, paletteOffset, paletteCount);
                            scratch_.push_back(entry);
                        }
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
            while (key.renderState.alphaMode != RenderAlphaMode::Blend && end < total
                   && scratch_[order_[end]].shader       == key.shader
                   && scratch_[order_[end]].mesh         == key.mesh
                   && scratch_[order_[end]].texture      == key.texture
                   && scratch_[order_[end]].renderState.alphaMode == key.renderState.alphaMode
                   && scratch_[order_[end]].renderState.alphaCutoff == key.renderState.alphaCutoff
                   && scratch_[order_[end]].renderState.doubleSided == key.renderState.doubleSided
                   && scratch_[order_[end]].renderState.outline == key.renderState.outline
                   && scratch_[order_[end]].layerMapCount == key.layerMapCount
                   && (key.layerMapCount == 0 ||
                       std::memcmp(scratch_[order_[end]].layerMap, key.layerMap,
                                   key.layerMapCount * sizeof(int)) == 0))
                ++end;

            const int offset = snap.instanceCount();
            for (int k = base; k < end; ++k)
                snap.addInstance() = scratch_[order_[k]].instance;

            snap.addBatch(key.shader, key.mesh, key.texture, offset, end - base,
                          key.layerMapCount > 0 ? key.layerMap : nullptr, key.layerMapCount,
                          key.renderState);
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

        // Zero-term driver: Flecs must run snapshot collection even when this
        // frame contains only MultiTexture- or Model-based renderables.
        world.system<>("RenderSnapshotSystem")
            .kind(flecs::OnUpdate)
            .run([this](flecs::iter& it) {
                const float deltaTime = static_cast<float>(it.delta_time());

                scratch_.clear();
                RenderSnapshot& snap = renderSnapShot.getWriteBuffer();
                snap.clear();
                collect();
                collectMultiTexture();
                collectModels(snap, deltaTime);
                submitBatches(snap);

                renderSnapShot.publish();
            });
    }

} // update
