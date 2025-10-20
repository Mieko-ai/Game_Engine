
#pragma once
#include "Components.h"
#include "../Resource Manager/EntityManager.h"
#include "SparseSet.h"

namespace ecs {
    class World_Entities {
    public:

        World_Entities() = default;
        ~World_Entities() = default;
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
        EntityManager entityManager = EntityManager();

        void addForce(Entity e, const glm::vec3& f);

    };
}
