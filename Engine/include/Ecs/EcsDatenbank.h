#pragma once
#include <mutex>

#include "EcsComponents.h"
#include "Ecs/SparseSet.h"
#include <shared_mutex>
#include <unordered_set>

#include <Ecs/TransformSparseSet.h>
#include "Ecs/HealthSparseSet.h"


#include "Resources/TextureManager.h"
#include "../../Engine/src/Ecs/AnimationSparseSet.h"

namespace ecs {
    class EcsDatenbank {
    public:
        EcsDatenbank() : transforms(parents), health(entityManager, parents) {}; // Wichtig: Konstruktor-Initialisierung


        // Ändere den Typ hier von SparseSet<Transformation> zu TransformSparseSet
        TransformSparseSet transforms;
        SparseSet<Parent> parents;

        SparseSet<Group> group;
        SparseSet<NameTag> nameTag;

        SparseSet<UseTexture> useTextures;
        SparseSet<TextureComponent> textures;
//        SparseSet<TextureHandle> texture_handle;
        SparseSet<Color> colors;

        /**
         *
         */
        AnimationSparseSet animation;
     //   SparseSet<AnimationStateComponent> animation_old;


        SparseSet<Mesh_key> mesh_key;
        SparseSet<MeshHandle> mesh_handle;
        SparseSet<ShaderId> shader_key;


        SparseSet<CollisionBody> colliders;
        SparseSet<Rigidbody> rigidbodies;

        SparseSet<BehaviorComponent> behaviors;

        SparseSet<AnimationSoundMap> animationSounds; // clip name → SoundID (Auto-Audio-Trigger)
        //TOdo ParticleEffect – falls VFX vorgesehen
        EntityManager entityManager;
        HealthSparseSet health;
        std::vector<CollisionEvent> collisionEvents_Array;
        std::unordered_set<uint64_t> collisionPairSet;
        std::unordered_set<Entity>   collidingEntities;



        void removeEntity(Entity e);

        void resetEcs();

        void destroyEntity(Entity entityToDestroy);

        void duplicateEntity(Entity entityID, Entity duplicateOf);

        bool collides(Entity a, Entity b);
        bool collidesWithAny(Entity a);

        // Sofortige Geometrie-Prüfung — unabhängig vom Frame-Cache
        bool collidesNow(Entity a, Entity b);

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

    };

}
