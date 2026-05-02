//
// Created by Konstantin on 31.03.2026.
//

#ifndef GAME_ENGINE_HEALTHSYSTEM_H
#define GAME_ENGINE_HEALTHSYSTEM_H
#include <unordered_map>

#include "../../../Game/globals.h"
#include "Physiks/CollisionSystem.h"
#include "core/SimpleTimer.h"
#include "Ecs/EntityManager.h"
#include "Behavior/BehaviorSystem.h"

static constexpr float damageInterval = 3.0f;

const float Void = -100;
inline void addVoidCollision(std::vector<std::pair<Entity, Entity>> & pairs, EcsDatenbank & world, float delta_time) {
    auto transformEntities = world.transforms.entities();

    for (Entity e : transformEntities) {
        if (world.transforms.get(e).position.y <= Void) {
            pairs.push_back(std::pair<Entity, Entity>(kInvalidEntity, e));        }
    }
}

// Muss beim World-Wechsel aufgerufen werden
inline std::unordered_map<uint64_t, SimpleTimer> activeHits;
inline void clearHealthSystem() { activeHits.clear(); }

inline void useHealth(ecs::EcsDatenbank &world, float deltaTime) {

    auto currentCollisions = getCollisions(world, ColliderType::Attackbox, ColliderType::Hitbox);

    addVoidCollision(currentCollisions, world, deltaTime);
    // Aktuelle Kollisionspaare als Set für schnellen Lookup
    std::unordered_set<uint64_t> currentPairs;
    for (auto [attacker, victim] : currentCollisions) {
        uint64_t key = (uint64_t)attacker << 32 | (uint64_t)victim;
        currentPairs.insert(key);
    }

    // Paare entfernen die nicht mehr kollidieren
    for (auto it = activeHits.begin(); it != activeHits.end(); ) {
        if (currentPairs.count(it->first) == 0)
            it = activeHits.erase(it);
        else
            ++it;
    }

    // Schaden bei neuem Kontakt — danach alle damageInterval Sekunden erneut
    for (auto [attacker, victim] : currentCollisions) {
        uint64_t key = (uint64_t)attacker << 32 | (uint64_t)victim;

        bool dealDamage = false;
        if (activeHits.count(key) == 0) {
            // Neuer Kontakt — sofort Schaden, Timer starten
            activeHits[key].start(damageInterval);
            dealDamage = true;
        } else if (activeHits[key].isFinished()) {
            // Timer abgelaufen, Entity noch in Box — erneut Schaden, Timer neu starten
            activeHits[key].start(damageInterval);
            dealDamage = true;
        }

        if (!dealDamage) continue;
        if (!world.health.has(victim)) continue;

        ecs::Health& health = world.health.get(victim);
        if (health.value <= 0) continue; // Bereits tot — keine weiteren Treffer verarbeiten

        health.value -= 1; // Todo: Resistenz oder Schadenswert hinzufügen

        // Oberste HP-Anzeige-Entity entfernen
        if (!health.healthpoints.empty()) {
            Entity hpEntity = health.healthpoints.top();
            health.healthpoints.pop();
            world.destroyEntity(hpEntity);
        }

        if (health.value <= 0) {
            activeHits.erase(key); // kein weiterer Timer-Schaden nach Tod

            // Projektile (Kinder der sterbenden Entity) sofort zerstören
            for (Entity child : getChildren(victim)) {
                world.destroyEntity(child);
                childToParent.erase(child);
            }
            parentToChildren.erase(victim);

            if (world.animation.hasClip(victim, "death")) {
                input = false;
                if (world.rigidbodies.has(victim)) {
                    world.rigidbodies.get(victim).velocity.x = 0.0f;
                    world.rigidbodies.get(victim).velocity.y = 0.0f;
                }
                world.animation.onAnimationFinished(victim, "death", [&world](Entity e) {
                    world.destroyEntity(e);
                    input = true;
                });
            } else {
                world.destroyEntity(victim);
            }
        } else {
            if (world.animation.hasClip(victim, "hurt")) {
                world.animation.onAnimationFinished(victim, "hurt", [](Entity e) {});
            }
        }
    }
}

inline void applyHealth(ecs::EcsDatenbank &world, float deltaTime, Entity entityID) {

}
#endif //GAME_ENGINE_HEALTHSYSTEM_H
