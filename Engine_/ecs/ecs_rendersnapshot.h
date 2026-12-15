//
// Created by Konstantin on 18.05.2026.
//

#ifndef GAME_ENGINE_ECS_RENDERSNAPSHOT_H
#define GAME_ENGINE_ECS_RENDERSNAPSHOT_H
#include "../core/ME_Plugin.h" //Todo Include
#include "core/SnapshotBuilder.h"
#include "render/renderSnapshot.h"
#include "render/ColliderDebug.h"
#include "resources/MeshLibary/ModelLibrary.h"
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

// Nur als Referenzparameter gebraucht; EcsComponents.h bleibt dem .cpp
// vorbehalten, damit dieser Header nicht die halbe Engine nachzieht.
namespace ecs { struct Transformation; }

namespace update {

    // Lage einer Entity im vorigen UND im aktuellen Tick. Eine Entity liefert
    // pro Frame mehrere Instanzen (ein Modell hat viele ModelParts), deshalb
    // stehen beide Lagen hier: der Vorzustand darf beim zweiten Part desselben
    // Frames nicht schon ueberschrieben sein.
    struct InterpolationState {
        glm::vec3 prevPosition{0.0f};
        glm::quat prevRotation{1.0f, 0.0f, 0.0f, 0.0f};
        glm::vec3 position{0.0f};
        glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
        uint64_t  lastFrame = 0;
        bool      initialized = false;
    };

    struct RenderEntry {
        ShaderType    shader;
        MeshID        mesh;
        TextureHandle texture;
        Instance3D    instance;
        RenderBatchState renderState{};
        int           layerMap[32]  = {};
        int           layerMapCount = 0;

        bool operator<(const RenderEntry& o) const noexcept {
            const int s = static_cast<int>(shader), os = static_cast<int>(o.shader);
            if (s != os)                           return s    < os;
            if (renderState.alphaMode != o.renderState.alphaMode)
                return renderState.alphaMode < o.renderState.alphaMode;
            if (renderState.outline != o.renderState.outline)
                return renderState.outline < o.renderState.outline;
            if (renderState.doubleSided != o.renderState.doubleSided)
                return renderState.doubleSided < o.renderState.doubleSided;
            if (renderState.alphaCutoff != o.renderState.alphaCutoff)
                return renderState.alphaCutoff < o.renderState.alphaCutoff;
            if (mesh    != o.mesh)                 return mesh    < o.mesh;
            if (texture != o.texture)              return texture < o.texture;
            if (layerMapCount != o.layerMapCount)  return layerMapCount < o.layerMapCount;
            if (layerMapCount > 0) {
                int c = std::memcmp(layerMap, o.layerMap, layerMapCount * sizeof(int));
                if (c != 0) return c < 0;
            }
            return false;
        }
    };

    class ecs_rendersnapshot : public ME_Plugin {
    public:
        explicit ecs_rendersnapshot(SnapshotBuilder<RenderSnapshot> &snapshotBuilder,
                                    SnapshotBuilder<std::vector<ColliderDebugBox>>& colliderSnapshot);

        void onRegister(flecs::world &world) override;

    private:
        SnapshotBuilder<RenderSnapshot>& renderSnapShot;
        SnapshotBuilder<std::vector<ColliderDebugBox>>& colliderDebugSnapshot_;
        std::vector<RenderEntry>         scratch_;
        std::vector<int>                 order_;
        std::unordered_map<flecs::entity_t, InterpolationState>  interpolationStates_;
        uint64_t                         frameCounter_ = 0;
        std::vector<int>                 paletteOffsets_;
        std::vector<int>                 nodePaletteOffsets_;
        std::vector<bool>                skinUsed_;
        flecs::world*                    world_ = nullptr;

        void collect();
        void collectMultiTexture();
        // Die Gelenkpose rechnet ecs_animation (AnimationPoseSystem, davor
        // registriert); hier entsteht nur noch die Matrixpalette daraus.
        void collectModels(RenderSnapshot& snap);
        void submitBatches(RenderSnapshot& snap);

        // Schreibt den Vorzustand in die Instanz und merkt die aktuelle Lage.
        // Mehrfachaufruf fuer dieselbe Entity im selben Frame ist erlaubt.
        void writeInterpolationState(Instance3D& instance, flecs::entity_t entity,
                                     const ecs::Transformation& transform);
        // Entfernt Zustaende von Entities, die in diesem Frame nichts gezeichnet
        // haben (zerstoert, gestreamt oder noch nicht fertig geladen).
        void pruneInterpolationStates();
    };

} // update

#endif //GAME_ENGINE_ECS_RENDERSNAPSHOT_H
