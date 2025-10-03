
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
        SparseSet<MeshHandle>   meshHandles;
        SparseSet<ShaderHandle> shaderHandles;

        SharedPool<MeshKey>       meshPool;
        SharedPool<std::string>   shaderPool;

        SparseSet<Collider>   colliders;
        SparseSet<Rigidbody>  rigidbodies;

        // SharedPool für Formen (mit Hasher)
        SharedPool<ShapeKey, ShapeKeyHasher> shapePool;
//hello
        //new für ecs
        // optional kleine Helfer:
        void addForce(Entity e, const glm::vec3& f);


        void assignMesh(Entity e, const MeshKey& mk);
        void removeMesh(Entity e);
        void assignShader(Entity e, const std::string& sk);
        void removeShader(Entity e);
    };
}
