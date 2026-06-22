//
// Created by Konstantin on 18.05.2026.
//

#ifndef GAME_ENGINE_ECS_RENDERSNAPSHOT_H
#define GAME_ENGINE_ECS_RENDERSNAPSHOT_H
#include "../core/ME_Plugin.h" //Todo Include
#include "core/SnapshotBuilder.h"
#include "render/renderSnapshot.h"
#include <cstring>
#include <vector>


namespace update {

    struct RenderEntry {
        ShaderType    shader;
        MeshID        mesh;
        TextureHandle texture;
        Instance3D    instance;
        int           layerMap[32]  = {};
        int           layerMapCount = 0;

        bool operator<(const RenderEntry& o) const noexcept {
            const int s = static_cast<int>(shader), os = static_cast<int>(o.shader);
            if (s != os)                           return s    < os;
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
        explicit ecs_rendersnapshot(SnapshotBuilder<RenderSnapshot> &snapshotBuilder);

        void onRegister(flecs::world &world) override;

    private:
        SnapshotBuilder<RenderSnapshot>& renderSnapShot;
        std::vector<RenderEntry>         scratch_;
        std::vector<int>                 order_;
        flecs::world*                    world_ = nullptr;

        void collect(flecs::iter& it);
        void collectMultiTexture();
        void submitBatches(RenderSnapshot& snap);
    };

} // update

#endif //GAME_ENGINE_ECS_RENDERSNAPSHOT_H