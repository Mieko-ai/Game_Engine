
#pragma once
#include <mutex>

#include "Components.h"
#include "EntityManager.h"
#include "SparseSet.h"
#include <shared_mutex>

namespace ecs {
    class World_Entities {
    public:

        World_Entities() = default;
        ~World_Entities() = default;

        SparseSet<Name> names;

        SparseSet<Transformation> transforms;

        SparseSet<UseTexture> useTextures;
        SparseSet<TextureComponent> textures;
        SparseSet<Texture_Handle> texture_handle;
        SparseSet<AnimationSet> animations;
        SparseSet<AnimationStateComponent> animation_states;
        SparseSet<Color> colors;


        SparseSet<Mesh_key> mesh_key;
        SparseSet<ShaderId> shader_key;


        SparseSet<Collider>   colliders;
        SparseSet<Rigidbody>  rigidbodies;

        EntityManager entityManager = EntityManager();

        [[nodiscard]] std::unique_lock<std::shared_mutex> lockForWrite() const { return std::unique_lock<std::shared_mutex>(worldMutex_); }
        [[nodiscard]] std::shared_lock<std::shared_mutex>  lockForRead() const  { return std::shared_lock<std::shared_mutex>(worldMutex_); }

        void removeEntity(Entity e);

        void addForce(Entity e, const glm::vec3& f);


    private:
        mutable std::shared_mutex worldMutex_;

    };

}
