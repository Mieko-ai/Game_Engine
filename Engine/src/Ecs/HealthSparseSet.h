//
// Created by Konstantin on 31.03.2026.
//

#ifndef GAME_ENGINE_HEALTHSPARSESET_H
#define GAME_ENGINE_HEALTHSPARSESET_H
#include "Ecs/EcsComponents.h"
#include "SparseSet.h"
#include <unordered_map>

namespace ecs { class EcsDatenbank; } // Forward Declaration — kein #include nötig

class HealthSparseSet : public ecs::SparseSet<ecs::Health> {
public:
    HealthSparseSet(EntityManager &entityManager, ecs::SparseSet<ecs::Parent> &parents)
        : entityManager(entityManager), parentSparseSet(parents) {}

    // Initialisiert oder ändert die Gesundheit einer Entity.
    // ecs wird für destroyEntity der HP-Entities genutzt.
    void setHealth(Entity entity, float newHealth, ecs::EcsDatenbank &ecs);

    // Setzt die lokale Position einer HP-Entity — einziger Weg um Positionen zu setzen.
    void setPosition(ecs::EcsDatenbank &ecs, Entity hp, glm::vec3 pos);

    // Löscht alle gespeicherten Offsets → nächster updateHealthPointPositions-Aufruf generiert neue.
    void resetHealthPointOffsets() { hpOffsets.clear(); }

    // Lädt HP-Entities beim ersten Aufruf und setzt ihre Positionen.
    void updateHealthPointPositions(ecs::EcsDatenbank &ecs);

    // Korrigiert den Scale aller bereits geladenen HP-Entities (muss jeden Frame aufgerufen werden).
    // Nötig weil der async Loader den Transform nach dem Laden mit dem falschen Scale aus der
    // .option-Datei überschreibt — dieser Fix greift im nächsten Frame nach dem Laden.
    void correctHealthPointScales(ecs::EcsDatenbank &ecs);

private:
    EntityManager &entityManager;
    ecs::SparseSet<ecs::Parent> &parentSparseSet;
    std::unordered_map<Entity, glm::vec3> hpOffsets; // lokaler Offset pro HP-Entity
};

#endif //GAME_ENGINE_HEALTHSPARSESET_H