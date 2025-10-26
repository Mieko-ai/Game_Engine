
#pragma once
#include "Components.h"
#include "../Resource Manager/EntityManager.h"
#include "SparseSet.h"

namespace ecs {
    class World_Entities {
    public:

        World_Entities() = default;
        ~World_Entities() = default;

        SparseSet<Name> names;
        SparseSet<Color> colors;

        SparseSet<Transformation> transforms;
        SparseSet<UseTexture> useTextures;
        SparseSet<TextureComponent> textures;
        SparseSet<Texture_Handle> texture_handle;

        SparseSet<Mesh_key> mesh_key;
        SparseSet<ShaderId> shader_key;


        SparseSet<Collider>   colliders;
        SparseSet<Rigidbody>  rigidbodies;

        EntityManager entityManager = EntityManager();

        void addForce(Entity e, const glm::vec3& f);

    };
}
