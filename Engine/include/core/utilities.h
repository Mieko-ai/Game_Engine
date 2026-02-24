//
// Created by Konstantin on 01.02.2026.
//

#ifndef GAME_ENGINE_UTILITIES_H
#define GAME_ENGINE_UTILITIES_H
#include "world/WorldBase.h"

namespace Update {
    void addInstance(
        RenderSnapshot& snapshot,
        ShaderType shaderId,
        MeshID meshId,
        int textureId,
        const std::optional<Instance3D>& (instanceData) = std::nullopt   // const-Referenz statt non-const
    ) {
        auto& bucket = snapshot.shaderBuckets[shaderId][meshId][textureId];

        if (instanceData.has_value()) {  // oder einfach: if (instanceData)
            bucket.instances.push_back(instanceData.value());  // .value() extrahiert den Wert
            // ODER:
            // bucket.instances.push_back(*instanceData);  // Dereferenzierung
        }
    }
}

#endif //GAME_ENGINE_UTILITIES_H