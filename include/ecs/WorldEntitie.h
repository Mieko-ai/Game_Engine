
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


        SparseSet<MeshId> meshes;
        SparseSet<ShaderId> shaders;


        SparseSet<Collider>   colliders;
        SparseSet<Rigidbody>  rigidbodies;
        // SharedPool für Formen (mit Hasher)
        // optional kleine Helfer:
        void addForce(Entity e, const glm::vec3& f);

    };
}
