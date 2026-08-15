//
// Created by Konstantin on 03.08.2026.
//

#ifndef GAME_ENGINE_ECS_SOLID_COLLISION_H
#define GAME_ENGINE_ECS_SOLID_COLLISION_H

#include "core/ME_Plugin.h"

class ChunkManager; // Forward-Decl — nur ein Zeiger für die Terrain-Auflösung

// Auflösungs-Plugin (läuft NACH der Detection, VOR ecs_movement). Registriert
// zwei Systeme:
//   • SolidResolution   – solide Entity-Entity-Kontakte, per inverser Masse
//                         aufgeteilt (zwei dynamische Solids stoßen sich um genau
//                         1× die Penetration ab — kein Doppel-Ausstoß).
//   • TerrainResolution – solide Rigidbodies gegen die Voxel-Blöcke (Blöcke sind
//                         keine Entities → hier detektiert UND aufgelöst).
// Alle Bewegungs-Korrekturen (rb.movement) liegen bewusst hier, nicht in der
// Detection.
class ecs_solid_collision : public ME_Plugin {
public:
    explicit ecs_solid_collision(ChunkManager* chunks = nullptr) : chunkManager_(chunks) {}

    void onRegister(flecs::world &world) override;

private:
    ChunkManager* chunkManager_ = nullptr;
};


#endif //GAME_ENGINE_ECS_SOLID_COLLISION_H
