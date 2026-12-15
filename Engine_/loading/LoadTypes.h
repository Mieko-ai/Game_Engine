#pragma once
#include <string>
#include <unordered_map>
#include <optional>
#include <vector>

#include <flecs.h>
#include <resources/EcsComponents.h>
#include "ecs/CollisionTags.h"
#include "../resources/ShaderLibary/ShaderLibary.h"
#include "../resources/TexturLibary/TextureManager.h"
#include "../resources/MeshLibary/MeshLibrary.h"
#include "world/ChunkMeshData.h"
#include "world/Chunk.h" // BlockId
#include "world/EditStore.h" // BlockEdit
#include "loading/ComponentApplicator.h" // EntityResources

// Ein geparster Collider (aus der JSON). Geometrie + Layer/Mask + Typ-Liste.
// Beim Anlegen wird daraus ein `Collider`-Component plus je Typ ein
// (coll::Type, coll::<Tag>)-Pair. Ein Collider kann also mehrere Typen tragen.
enum class CollTypeTag { Solid, Hitbox, Attackbox, Trigger };

struct ParsedCollider {
    glm::vec3 size{1.0f};
    glm::vec3 offset{0.0f};
    CollisionLayers layer{};
    CollisionLayers mask{};
    std::vector<CollTypeTag> types;
};

// Hängt die Typ-Pairs (coll::Type, coll::<Tag>) an eine Collider-Entity.
inline void addColliderTypeTags(flecs::entity e, const std::vector<CollTypeTag>& types) {
    for (CollTypeTag t : types) {
        switch (t) {
            case CollTypeTag::Solid:     e.add<coll::Type, coll::Solid>();     break;
            case CollTypeTag::Hitbox:    e.add<coll::Type, coll::Hitbox>();    break;
            case CollTypeTag::Attackbox: e.add<coll::Type, coll::Attackbox>(); break;
            case CollTypeTag::Trigger:   e.add<coll::Type, coll::Trigger>();   break;
        }
    }
}

// EntityResources (das Ergebnis eines Ladevorgangs) lebt in
// loading/ComponentApplicator.h: es ist keine feste Component-Liste mehr,
// sondern eine Folge von Applikatoren, die ComponentRegistry aus der JSON
// baut. Neue Components kommen deshalb nach resources/ComponentBindings.cpp,
// nicht hierher.

struct ChunkLoadRequest {
    int chunkX    = 0;
    int chunkZ    = 0;
    int lodLevel  = 0;
    bool highPriority = false;
    std::vector<BlockId> blocksCopy; // snapshot of blocks[] for thread-safe meshing
    NeighborMasks neighbors;     // neighbour boundary solidity for cross-chunk culling
    // Fernband (Phase 2): aus der Spaltenfunktion meshen statt aus Voxeln —
    // blocksCopy bleibt leer (kein 32-KB-Snapshot pro fernem Chunk).
    bool farTile = false;
    // Fern-Region (Phase 3): EIN Mesh für die ganze 8×8-Region in Zell-Einheiten;
    // chunkX/chunkZ tragen den Region-Eck-Chunk (regionX*8, regionZ*8).
    bool regionTile = false;
    // Worker-Generierung (Density-Pyramide): der Worker füllt die Blöcke selbst
    // aus der Dichtefunktion (densityFillBlocks) — blocksCopy bleibt leer, kein
    // 32-KB-Snapshot und kein Fill-Stall auf dem Update-Thread. NUR ANHÄNGEN:
    // die Feldpositionen davor sind durch Aggregate-Inits gepinnt.
    bool generate   = false;
    int  genLattice = 4; // Abtastgitter für densityFillBlocks (config densityLattice)
    // Spieler-Edits dieses Chunks (Snapshot aus dem EditStore, Update-Thread).
    // Der Worker legt sie NACH densityFillBlocks über die generierten Blöcke —
    // Edits sind damit autoritativ über dem prozeduralen Terrain.
    std::vector<BlockEdit> edits;
    // Fern-Builds (farTile/regionTile): Edits des ABGEDECKTEN BEREICHS in Welt-
    // koordinaten. Das Fernband baut aus der Dichte und kennt keine Voxel — ohne
    // diese Liste blieben gebaute Strukturen in der Ferne unsichtbar.
    std::vector<AreaEdit> areaEdits;
    // Snapshot of per-block state. Appended so existing aggregate initializers
    // keep their field positions; the mesher needs blockVolume on the worker.
    std::vector<Block_Data> blockDataCopy;
    // LOD 3 adaptive surface bordering finer voxel geometry: only these sides
    // need a transition wall. Appended to preserve aggregate initializer layout.
    uint8_t terrainTransitionMask = 0;
};

struct ChunkMeshResult {
    int chunkX   = 0;
    int chunkZ   = 0;
    int lodLevel = 0;
    ChunkMeshData meshData;
    bool valid = false;
    bool farTile = false; // Ergebnis eines Fernband-Requests (Routing in commitChunkResults)
    bool regionTile = false; // Fern-Region-Mesh (Phase 3), chunkX/chunkZ = Region-Eck-Chunk
    // Worker-generierte Blöcke (generate-Request): nicht-leer ⇔ der Commit muss
    // sie in den Chunk übernehmen (auch Luft-Chunks liefern volle 32k Nullen).
    std::vector<BlockId> genBlocks;
    std::vector<Block_Data> genBlockData;
};

struct LoadRequest {
    Entity entityId   = kInvalidEntity;
    std::optional<glm::vec3> pos;
    std::string szene_File = "empty";
    std::string style_tag  = "empty";
    std::optional<ChunkLoadRequest> chunkRequest;
};

struct LoadResult {
    Entity entityId   = kInvalidEntity;
    std::optional<glm::vec3> pos;
    EntityResources resources;
    std::string errorMsg = "Daten noch nicht initializiert";
    std::optional<ChunkMeshResult> chunkResult;
};
