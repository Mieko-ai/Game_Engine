#pragma once
#include <mutex>
#include <queue>

#include "Components.h"
#include "EntityManager.h"
#include "SparseSet.h"
#include <shared_mutex>


namespace ecs {
    class Ecs_Datenbank {
    public:
        Ecs_Datenbank() = default;

        ~Ecs_Datenbank() = default;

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


        SparseSet<Collider> colliders;
        std::vector<CollisionEvent> events;

        SparseSet<PhysicsMaterial> physicsMaterials;
        SparseSet<Rigidbody> rigidbodies;

        EntityManager entityManager = EntityManager();

        [[nodiscard]] std::unique_lock<std::shared_mutex> lockForWrite() const {
            return std::unique_lock<std::shared_mutex>(worldMutex_);
        }

        [[nodiscard]] std::shared_lock<std::shared_mutex> lockForRead() const {
            return std::shared_lock<std::shared_mutex>(worldMutex_);
        }

        void removeEntity(Entity e);

        void destroyEntity(Entity entityToDestroy);

        void duplicateEntity(Entity entityID, Entity duplicateOf);

        void addForce(Entity e, const glm::vec3 &f);

        template<typename... ComponentStores>
        void removeEntityFrom(Entity entityToDestroy, ComponentStores &... componentStores) {
            // Fold-Expression: ruft für alle Stores removeEntity(entityToDestroy) auf
            (componentStores.remove(entityToDestroy), ...);
        }

        template<typename... ComponentStores>
        void duplicate(Entity insert_entityID, Entity duplicateOf, ComponentStores &... componentStores) {
            // Fold-Expression: ruft für alle Stores removeEntity(entityToDestroy) auf
            (componentStores.duplicate(insert_entityID, duplicateOf), ...);
        }

    private:
        mutable std::shared_mutex worldMutex_;
    };
}
