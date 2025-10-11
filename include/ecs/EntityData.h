
#pragma once
#include "Components.h"
#include "SparseSet.h"

namespace ecs {
    class EntityData {
    public:



        SparseSet<MeshId> meshes;
        SparseSet<ShaderId> shaders;

        SparseSet<Name> names;



        SparseSet<Collider>   colliders;
        SparseSet<Rigidbody>  rigidbodies;
        // SharedPool für Formen (mit Hasher)
        // optional kleine Helfer:
        void addForce(Entity e, const glm::vec3& f);



        // void assignMesh(Entity e, const MeshKey& mk);
        // void removeMesh(Entity e);
        // void assignShader(Entity e, const std::string& sk);
        // void removeShader(Entity e);
    };
}
