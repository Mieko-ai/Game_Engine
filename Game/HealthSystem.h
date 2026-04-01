//
// Created by Konstantin on 31.03.2026.
//

#ifndef GAME_ENGINE_HEALTHSYSTEM_H
#define GAME_ENGINE_HEALTHSYSTEM_H
#include <unordered_set>
#include "Physiks/CollisionSystem.h"

inline void useHealth(ecs::EcsDatenbank &world, float deltaTime) {
    // Speichert aktive (attacker, victim)-Paare — Schaden wird nur einmal pro Kontakt vergeben
    static std::unordered_set<uint64_t> activeHits;

    auto currentCollisions = getCollisions(world, ColliderType::Attackbox, ColliderType::Hitbox);

    // Aktuelle Kollisionspaare als Set für schnellen Lookup
    std::unordered_set<uint64_t> currentPairs;
    for (auto [attacker, victim] : currentCollisions) {
        uint64_t key = (uint64_t)attacker << 32 | (uint64_t)victim;
        currentPairs.insert(key);
    }

    // Paare entfernen die nicht mehr kollidieren
    for (auto it = activeHits.begin(); it != activeHits.end(); ) {
        if (currentPairs.count(*it) == 0)
            it = activeHits.erase(it);
        else
            ++it;
    }

    // Schaden nur bei neuen Kollisionen vergeben
    for (auto [attacker, victim] : currentCollisions) {
        uint64_t key = (uint64_t)attacker << 32 | (uint64_t)victim;
        if (activeHits.count(key)) continue; // Kontakt läuft bereits — kein erneuter Schaden
        activeHits.insert(key);

        if (!world.health.has(victim)) continue;
        ecs::Health& health = world.health.get(victim);
        health.value -= 1; // Todo: Resistenz oder Schadenswert hinzufügen

        // Oberste HP-Anzeige-Entity entfernen
        if (!health.healthpoints.empty()) {
            Entity hpEntity = health.healthpoints.top();
            health.healthpoints.pop();
            world.destroyEntity(hpEntity);
        }

        if (health.value <= 0) {
            world.destroyEntity(victim);
        }
    }
}

inline void applyHealth(ecs::EcsDatenbank &world, float deltaTime, Entity entityID) {

}
#endif //GAME_ENGINE_HEALTHSYSTEM_H
