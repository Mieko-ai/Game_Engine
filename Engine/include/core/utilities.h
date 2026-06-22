//
// Created by Konstantin on 01.02.2026.
//

#ifndef GAME_ENGINE_UTILITIES_H
#define GAME_ENGINE_UTILITIES_H
#include "world/WorldBase.h"

namespace Update {
    inline void addInstance(
        RenderSnapshot& snapshot,
        ShaderType shaderId,
        MeshID meshId,
        int textureId,
        const std::optional<Instance3D>& instanceData = std::nullopt
    ) {
        int offset = snapshot.instanceCount();
        Instance3D& inst = snapshot.addInstance();
        if (instanceData.has_value()) {
            inst = instanceData.value();
        }
        snapshot.addBatch(shaderId, meshId, static_cast<TextureHandle>(textureId), 0, offset, 1);
    }
}

#endif //GAME_ENGINE_UTILITIES_H