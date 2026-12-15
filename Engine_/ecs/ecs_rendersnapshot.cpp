//
// Created by Konstantin on 18.05.2026.
//

#include "ecs_rendersnapshot.h"
#include <resources/EcsComponents.h>
#include "ecs/CollisionTags.h"
#include <algorithm>
#include <cstring>
#include <numeric>
#include <iostream>

namespace update {

    int MAX_BATCHES   = 64;
    int MAX_INSTANCES = 1024;
    // Ohne Vorab-Reservierung startete die Palette bei Kapazitaet 0 und
    // verdoppelte sich; jedes addBoneMatrix() realloziert dabei den GANZEN
    // Snapshot-Block und kopiert ihn um — auf dem Update-Thread, mitten im
    // Tick. Ein 65-Joint-Rig loeste so ~7 Reallokationen pro Puffer-Slot aus.
    int MAX_BONE_MATRICES = 2048;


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

    void ecs_rendersnapshot::writeInterpolationState(Instance3D& instance,
                                                     flecs::entity_t entity,
                                                     const ecs::Transformation& transform)
    {
        InterpolationState& state = interpolationStates_[entity];
        if (state.lastFrame != frameCounter_) {
            // Erste Beruehrung in diesem Frame: die Lage des vorigen Frames
            // wird zum Vorzustand. Beim allerersten Mal gibt es keinen, dann
            // ist prev == cur und es wird schlicht nicht interpoliert.
            if (state.initialized) {
                state.prevPosition = state.position;
                state.prevRotation = state.rotation;
            } else {
                state.prevPosition = transform.position;
                state.prevRotation = transform.rotation;
                state.initialized  = true;
            }
            state.position  = transform.position;
            state.rotation  = transform.rotation;
            state.lastFrame = frameCounter_;
        }

        instance.prevWorldPosX = state.prevPosition.x;
        instance.prevWorldPosY = state.prevPosition.y;
        instance.prevWorldPosZ = state.prevPosition.z;
        instance.prevQuatX     = state.prevRotation.x;
        instance.prevQuatY     = state.prevRotation.y;
        instance.prevQuatZ     = state.prevRotation.z;
        instance.prevQuatW     = state.prevRotation.w;
    }

    void ecs_rendersnapshot::pruneInterpolationStates()
    {
        for (auto it = interpolationStates_.begin(); it != interpolationStates_.end();) {
            if (it->second.lastFrame != frameCounter_)
                it = interpolationStates_.erase(it);
            else
                ++it;
        }
    }

    ecs_rendersnapshot::ecs_rendersnapshot(
        SnapshotBuilder<RenderSnapshot>& snapshotBuilder,
        SnapshotBuilder<std::vector<ColliderDebugBox>>& colliderSnapshot)
        : renderSnapShot(snapshotBuilder), colliderDebugSnapshot_(colliderSnapshot) {}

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

                        RenderEntry entry{
                            shaderIDs[i].value,
                            meshId,
                            textures[i].handle,
                            toInstance3D(transforms[i], textures[i])
                        };
                        writeInterpolationState(entry.instance, it.entity(i), transforms[i]);
                        scratch_.push_back(entry);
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
                        writeInterpolationState(entry.instance, it.entity(i), transforms[i]);
                        scratch_.push_back(entry);
                    }
                }
            });
    }

    void ecs_rendersnapshot::collectModels(RenderSnapshot& snap)
    {
        if (!world_) return;

        // Die Pose selbst rechnet ecs_animation (AnimationPoseSystem), das in
        // WorldBase::setUpWorld VOR diesem System registriert ist. Hier wird
        // nur noch die Matrixpalette daraus gebaut und gebatcht.
        world_->query<ecs::ShaderId, ecs::ModelComponent,
                      ecs::SkeletalPose, ecs::Transformation>()
            .run([this, &snap](flecs::iter& it) {
                while (it.next()) {
                    auto models = it.field<ecs::ModelComponent>(1);
                    auto poses = it.field<ecs::SkeletalPose>(2);
                    auto transforms = it.field<ecs::Transformation>(3);

                    for (auto i : it) {
                        const flecs::entity entity = it.entity(i);
                        std::shared_ptr<const ModelAsset> model =
                            ModelLibrary::getReadyModel(models[i].handle);
                        if (!model) continue;
                        // Noch keine gueltige Pose in diesem Frame (Modell gerade
                        // erst fertig geworden) — dann lieber nichts zeichnen als
                        // mit einer leeren Palette.
                        if (!poses[i].valid) continue;
                        const ModelPoseScratch& pose = poses[i].pose;

                        // Palette nur fuer Skins bauen, die ein ModelPart wirklich
                        // benutzt. Das Player-Rig fuehrt einen 65-Gelenk-Skin, den
                        // KEIN Part referenziert (die Teile haengen starr an
                        // Bone-Nodes) — der wurde bisher jeden Frame umsonst
                        // berechnet und hochgeladen.
                        skinUsed_.assign(model->skins.size(), false);
                        for (const ModelPart& part : model->parts)
                            if (part.skin >= 0 &&
                                static_cast<size_t>(part.skin) < skinUsed_.size())
                                skinUsed_[static_cast<size_t>(part.skin)] = true;

                        paletteOffsets_.assign(model->skins.size(), 0);
                        for (size_t skinIndex = 0; skinIndex < model->skins.size(); ++skinIndex) {
                            if (!skinUsed_[skinIndex]) continue;
                            const ModelSkin& skin = model->skins[skinIndex];
                            paletteOffsets_[skinIndex] = snap.boneMatrixCount();
                            for (size_t jointIndex = 0; jointIndex < skin.jointNodes.size(); ++jointIndex) {
                                const uint32_t node = skin.jointNodes[jointIndex];
                                if (node >= pose.globalMatrices.size()) continue;
                                const glm::mat4 inverseBind = jointIndex < skin.inverseBindMatrices.size()
                                    ? skin.inverseBindMatrices[jointIndex]
                                    : glm::mat4(1.0f);
                                snap.addBoneMatrix(pose.globalMatrices[node] * inverseBind);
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
                                       static_cast<size_t>(part.node) < pose.globalMatrices.size()) {
                                int& nodeOffset = nodePaletteOffsets_[static_cast<size_t>(part.node)];
                                if (nodeOffset < 0)
                                    nodeOffset = snap.addBoneMatrix(
                                        pose.globalMatrices[static_cast<size_t>(part.node)]);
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
                            writeInterpolationState(entry.instance, entity.id(), transforms[i]);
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
            renderSnapShot.getWriteBuffer().reserve(MAX_BATCHES, MAX_INSTANCES,
                                                    MAX_BONE_MATRICES);
            renderSnapShot.publish();
        }

        // Zero-term driver: Flecs must run snapshot collection even when this
        // frame contains only MultiTexture- or Model-based renderables.
        world.system<>("RenderSnapshotSystem")
            .kind(flecs::OnUpdate)
            .run([this](flecs::iter& it) {
                const float deltaTime = static_cast<float>(it.delta_time());

                ++frameCounter_;
                scratch_.clear();
                RenderSnapshot& snap = renderSnapShot.getWriteBuffer();
                snap.clear();
                collect();
                collectMultiTexture();
                collectModels(snap);
                pruneInterpolationStates();
                submitBatches(snap);

                // Zeitstempel fuer die Render-Interpolation: der Render-Thread
                // blendet ab hier vom vorigen zum aktuellen Tick, waehrend der
                // naechste Tick gerechnet wird. deltaTime ist der beste
                // Schaetzer fuer die Laenge des kommenden Intervalls.
                snap.setPublishTiming(glfwGetTime(), deltaTime);

#ifdef GAME_DEV_TOOLS
                // Collider-Daten separat veröffentlichen, damit Debug-Ansichten
                // keine gleichzeitige Flecs-Abfrage vom Render-Thread benötigen.
                auto& colliderBoxes = colliderDebugSnapshot_.getWriteBuffer();
                colliderBoxes.clear();
                world_->query<Collider>().run([&](flecs::iter& colliderIt) {
                    while (colliderIt.next()) {
                        for (auto i : colliderIt) {
                            const flecs::entity colliderEntity = colliderIt.entity(i);
                            const flecs::entity owner = coll::ownerOf(colliderEntity);
                            if (!owner.has<ecs::Transformation>()) continue;

                            uint8_t types = 0;
                            if (colliderEntity.has<coll::Type, coll::Solid>())
                                types |= COLLIDER_DEBUG_SOLID;
                            if (colliderEntity.has<coll::Type, coll::Hitbox>())
                                types |= COLLIDER_DEBUG_HITBOX;
                            if (colliderEntity.has<coll::Type, coll::Attackbox>())
                                types |= COLLIDER_DEBUG_ATTACKBOX;
                            if (colliderEntity.has<coll::Type, coll::Trigger>())
                                types |= COLLIDER_DEBUG_TRIGGER;
                            if (types == 0) continue;

                            const Collider& collider = colliderEntity.get<Collider>();
                            ColliderDebugBox box;
                            box.center = owner.get<ecs::Transformation>().position + collider.offset;
                            box.size = collider.size;
                            box.types = types;
                            box.category = ColliderDebugCategory::Entity;
                            colliderBoxes.push_back(box);
                        }
                    }
                });
#endif

                renderSnapShot.publish();
#ifdef GAME_DEV_TOOLS
                colliderDebugSnapshot_.publish();
#endif
            });
    }

} // update
