#pragma once
#include <string>
#include <unordered_map>
#include <optional>
#include <vector>

#include <flecs.h>
#include "Ecs/EcsComponents.h"
#include "Resources/ShaderLibary.h"
#include "Resources/TextureManager.h"
#include "Resources/MeshLibrary.h"
#include "world/ChunkMeshData.h"
#include "world/Chunk.h" // BlockId
#include "world/EditStore.h" // BlockEdit

// Unified entity resource – loaded from a single JSON asset file.
// Replaces the old StylesheetResourses + OptionsheetRessourses split.
struct EntityResources {
    // Render
    std::optional<MeshHandle>              mesh_handle;
    std::optional<ShaderType>              shaderID;
    glm::vec4                              color         = glm::vec4(1.0f);
    std::optional<std::string>             group;
    std::optional<std::string>             name;
    glm::vec3                              scale         = glm::vec3(1.0f);
    bool                                   visible       = false;
    bool                                   useTexture    = false;
    std::optional<TextureHandle>           texture_handle;
    std::optional<ecs::MultiTextureComponent> multi_texture_component;

    // Animation
    std::optional<ecs::AnimationSet>       animationSet;
    std::unordered_map<std::string, std::string> animationSoundPaths;

    // Behavior
    std::optional<ecs::BehaviorComponent>  behavior;

    // Physics
    std::optional<ecs::Rigidbody>          rigidbody;
    std::optional<ecs::CollisionBody>      collision_body;

    // Stats
    std::optional<float>                   health;

    // Writes all components onto a flecs entity.
    // Animation sounds are NOT loaded here – handle in commitToWorld (needs audio system).
    void applyToWorld(flecs::entity entity) const {
        if (!entity.has<ecs::Transformation>())
            entity.set<ecs::Transformation>(ecs::Transformation{});
        entity.get_mut<ecs::Transformation>().scale *= scale;

        if (shaderID.has_value())
            entity.set<ecs::ShaderId>({*shaderID});
        entity.set<ecs::Color>({color});
        if (mesh_handle.has_value())
            entity.set<MeshHandle>(*mesh_handle);

        if (group.has_value())
            entity.set<ecs::Group>({*group});
        if (name.has_value())
            entity.set<ecs::NameTag>({*name});

        if (animationSet.has_value())
            entity.set<ecs::AnimationSet>(*animationSet);

        if (behavior.has_value())
            entity.set<ecs::BehaviorComponent>(*behavior);

        if (rigidbody.has_value())
            entity.set<ecs::Rigidbody>(*rigidbody);
        if (collision_body.has_value())
            entity.set<ecs::CollisionBody>(*collision_body);

        if (useTexture && multi_texture_component.has_value() && multi_texture_component->count > 0) {
            ecs::MultiTextureComponent resolved = *multi_texture_component;
            for (int i = 0; i < resolved.count; i++)
                resolved.baseLayers[i] = TextureManager::getBaseLayerFromHandle(resolved.handles[i]);
            entity.set<ecs::MultiTextureComponent>(resolved);
            entity.set<ecs::UseTexture>({true});
        } else if (useTexture && texture_handle.has_value()) {
            ecs::TextureComponent texComp{};
            texComp.handle          = *texture_handle;
            texComp.baseLayer       = TextureManager::getBaseLayerFromHandle(*texture_handle);
            texComp.layerFromBase   = 0;
            texComp.frameCountTotal = 0;
            entity.set<ecs::TextureComponent>(texComp);
            entity.set<ecs::UseTexture>({true});
        }

        if (health.has_value())
            entity.set<ecs::Health>({*health});
    }
};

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
