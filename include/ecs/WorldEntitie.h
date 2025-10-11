
#pragma once
#include "Components.h"
#include "SparseSet.h"

namespace ecs {
    class WorldEntitie {
    public:

        // Pools/Komponenten:
        SparseSet<Name> names;
        SparseSet<Color> colors;

        SparseSet<Transformation> transforms;
        SparseSet<UseTexture> useTextures;
        SparseSet<EntityDataID> entityDataID;
    };
}
