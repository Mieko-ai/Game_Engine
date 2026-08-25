//
// Flecs-Tags für Collider-Typen. Ein Collider (Component `Collider`) trägt seine
// Typen als Pairs (coll::Type, coll::<Tag>) — ein Collider kann mehrere Typen
// haben (z. B. Solid UND Hitbox). Query z. B. .with<coll::Type, coll::Solid>().
//
// Bewusst eigener Namespace, damit es nicht mit dem (für's Alt-Spiel erhaltenen)
// `enum class ColliderType` aus EcsComponents.h kollidiert.
//
#pragma once

#include <flecs.h>
#include <resources/EcsComponents.h>

namespace coll {
    struct Type {};      // Relationship
    struct Solid {};     // Ziel-Tags (die eigentlichen Typen)
    struct Hitbox {};
    struct Attackbox {};
    struct Trigger {};

    // Owner-Entity eines Colliders: der Collider selbst, wenn er eine
    // Transformation trägt (Haupt-Collider am Objekt), sonst sein Parent
    // (Child-Collider — Weltposition/Rigidbody gehören dem Parent).
    inline flecs::entity ownerOf(flecs::entity e) {
        if (e.has<ecs::Transformation>()) return e;
        flecs::entity p = e.parent();
        return p.is_valid() ? p : e;
    }
}
