#include "ecs/EcsDatenbank.h"
#include "Physiks/CollisionDetector.h"

// 🔥 Wichtig: Zugriff auf Behavior-Globals
#include "Behavior/BehaviorSystem.h"

namespace ecs {

    void EcsDatenbank::removeEntity(Entity e) {
        group.remove(e);
        nameTag.remove(e);
        transforms.remove(e);
        rigidbodies.remove(e);
        useTextures.remove(e);
        textures.remove(e);
        animation.remove(e);
        colors.remove(e);
        mesh_key.remove(e);
        mesh_handle.remove(e);
        shader_key.remove(e);
        colliders.remove(e);
        behaviors.remove(e);
        animationSounds.remove(e);
        health.remove(e);

        animation.removeCallbackFor(e);

        entityManager.destroyEntity(e);
    }

    void EcsDatenbank::resetEcs() {
        // --- Komponenten ---
        group.clear();
        nameTag.clear();
        transforms.clear();
        rigidbodies.clear();
        useTextures.clear();
        textures.clear();
        animation.clear();
        colors.clear();
        mesh_key.clear();
        mesh_handle.clear();
        shader_key.clear();
        colliders.clear();
        behaviors.clear();
        animationSounds.clear();
        health.clear();

        // --- Collision Cache ---
        collisionPairSet.clear();
        collidingEntities.clear();

        // --- Behavior-System (🔥 WICHTIG) ---
        clearBehaviorSystemState();

        // --- EntityManager ---
        entityManager.clear();
    }

    void EcsDatenbank::destroyEntity(Entity entityToDestroy) {

        // ❗ Safety: wenn schon tot → nix tun
        if (!entityManager.isAlive(entityToDestroy))
            return;

        // =========================================================
        // 1. CHILDREN ZUERST (Kopie!)
        // =========================================================
        if (parentToChildren.count(entityToDestroy)) {
            auto children = parentToChildren[entityToDestroy]; // Kopie!

            for (Entity child : children) {
                destroyEntity(child); // rekursiv
            }

            parentToChildren.erase(entityToDestroy);
        }

        // =========================================================
        // 2. AUS PARENT ENTFERNEN
        // =========================================================
        if (childToParent.count(entityToDestroy)) {
            Entity parent = childToParent[entityToDestroy];

            auto &siblings = parentToChildren[parent];
            siblings.erase(
                std::remove(siblings.begin(), siblings.end(), entityToDestroy),
                siblings.end()
            );

            childToParent.erase(entityToDestroy);
        }

        // =========================================================
        // 3. TIMER CLEANUP (🔥 DEIN URSPRUNGSPROBLEM)
        // =========================================================
        chase_projektile_timer.erase(entityToDestroy);
        patrol_projektile_timer.erase(entityToDestroy);

        // =========================================================
        // 4. KOMPONENTEN ENTFERNEN
        // =========================================================
        removeEntityFrom(entityToDestroy,
            group,
            nameTag,
            transforms,
            rigidbodies,
            useTextures,
            textures,
            animation,
            colors,
            mesh_key,
            mesh_handle,
            shader_key,
            colliders,
            behaviors,
            animationSounds
        );

        health.remove(entityToDestroy);
        animation.removeCallbackFor(entityToDestroy);

        // =========================================================
        // 5. FINAL: ENTITY KILLEN
        // =========================================================
        entityManager.destroyEntity(entityToDestroy);
    }

    void EcsDatenbank::duplicateEntity(Entity entityID, Entity duplicateOf) {
        duplicate(entityID, duplicateOf,
            group,
            nameTag,
            transforms,
            rigidbodies,
            useTextures,
            animation,
            colors,
            mesh_key,
            shader_key,
            colliders
        );
    }

    bool EcsDatenbank::collidesNow(Entity a, Entity b) {
        if (!colliders.has(a) || !colliders.has(b))   return false;
        if (!transforms.has(a) || !transforms.has(b)) return false;

        const CollisionBody &ca = colliders.get(a);
        const CollisionBody &cb = colliders.get(b);

        if ((ca.mask & cb.layer) == 0 || (cb.mask & ca.layer) == 0)
            return false;

        CollisionEvent event;
        return ColliderLogic::checkCollision(a, b, *this, event);
    }

    bool EcsDatenbank::collides(Entity a, Entity b) {
        Entity lo = std::min(a, b);
        Entity hi = std::max(a, b);
        return collisionPairSet.count((uint64_t)lo << 32 | (uint64_t)hi) > 0;
    }

    bool EcsDatenbank::collidesWithAny(Entity a) {
        return collidingEntities.count(a) > 0;
    }

    void EcsDatenbank::addForce(Entity e, const glm::vec3 &f) {
        if (auto* rb = rigidbodies.try_get(e, "1"))
            rb->forceAccum += f;
    }

} // namespace ecs