//
// Terrain-/Chunk-Schicht über WorldBase (Aufräum-Refactor 2026-07-14).
//
// WorldBase = reiner Core (Fenster/ECS/Input/Kamera/Loop/Entities); ALLES
// Chunk-/Terrain-bezogene lebt hier: Streaming + Worker-Generierung
// (Density-Pyramide), Fernband (Tiles/Regionen), Fog, Start-Preload,
// Chunk-Rendering inkl. drawstats-Diagnose. Welten mit Terrain erben von
// TerrainWorld; die Verdrahtung läuft über die virtuellen Terrain-Hooks
// der Basisklasse (consumeChunkResults/updateTerrain/renderTerrain/currentFog).
//

#ifndef GAME_ENGINE_TERRAINWORLD_H
#define GAME_ENGINE_TERRAINWORLD_H

#include "WorldBase.h"
#include "world/ChunkManager.h"
#include "world/BlockLib.h"
#include "world/GameConfig.h"
#include "world/TerrainSource.h"

class TerrainWorld : public WorldBase {
public:
    TerrainWorld(Window& window) : WorldBase(window) {}

    // Core-Setup der Basis + komplettes Terrain-Setup (game.json, LOD-Bänder,
    // Layer-Culling, Far-Plane, Loaderloop-/RegionMeshStore-Wiring).
    void setUpWorld() override;

    // Default reload: re-mesh all existing chunks. Worlds with their own scene
    // setup (e.g. flecsSystemTest) override this to fully reload the chunk scene.
    void reload() override;

    // Blockierendes Start-Preload: pumpt Streaming/Meshing/Commit auf dem
    // Setup-Thread und lädt alles VOR dem ersten Frame auf die GPU. Nur vor
    // startUpdateLoop() aufrufen (chunkManager_ noch single-threaded, GL-Kontext
    // gehört dem Main-Thread). radiusChunks <= 0 = aus.
    void waitForLoadedChunks(int radiusChunks);

protected:
    // ── Hooks der Basisklasse ────────────────────────────────────────────────
    void consumeChunkResults(std::vector<LoadResult>& results) override;
    void updateTerrain(float deltaTime) override;
    void renderTerrain() override;

    // Fog: Start/Ende aus renderDistanceChunks_ abgeleitet — zentral, damit
    // das Ende unter der Far-Plane bleibt ((rd+2)*16*1.5).
    render::FogParams currentFog() const override {
        render::FogParams fog;
        fog.color = fogColor_;
        fog.end   = renderDistanceChunks_ * CHUNK_SIZE * 0.95f;
        fog.start = 0.6f * fog.end;
        return fog;
    }

    // ── Terrain-Zustand (umgezogen aus WorldBase) ────────────────────────────
    ChunkManager chunkManager_;
    BlockLib     blockLib_;
    game::GameConfig config_; // aus assets/MiekoEngine/config/game.json (setUpWorld)
    int globalLodLevel_ = 1;
    int renderDistanceChunks_ = 100; // Radius in Chunks (Chebyshev) für Culling + Zeichnen (= Fernband-Außenkante)

    // Nahband-Radius (Phase 2): nur bis hier existieren volle Voxel-Chunks (32 KB
    // blocks + Edits). Dahinter bis renderDistanceChunks_: Fernband aus heightGen_
    // (Meshes ohne Blockdaten). >= renderDistanceChunks_ ⇒ Fernband aus (Parität mit altem Verhalten).
    int fullVoxelRadiusChunks_  = 24;
    int farStreamBudgetPerTick_ = 128; // Fern-Requests sind winzig (kein 32-KB-Snapshot)

    // Region-Batching (Phase 1): Chunk-Meshes je 8×8-Region in gemeinsamen Buffern,
    // ein MultiDraw pro Region-Bucket. false = alter per-Chunk-Pfad (Fallback).
    static constexpr bool kUseRegionRendering = true;

    // Fern-Region-Tiles (Phase 3): jenseits des Chunk-Tile-Rings EIN Mesh pro
    // 8×8-Region statt 64 Einzel-Tiles (weniger State/Sub-Draws/Queries/GPU-MB).
    // Greift nur mit kUseRegionRendering; false ⇒ exakt Phase-2-Verhalten
    // (Chunk-Tiles bis renderDistance) — Paritäts-Toggle für A/B-Vergleiche.
    static constexpr bool kUseFarRegionTiles = true;

    // Fern-Pool-Zeichnung per glMultiDrawElementsIndirect (true) oder als
    // Fallback-Schleife mit Current-Value-Origin (false) — Diagnose-A/B gegen
    // Treiber-Eigenheiten bei baseInstance/Instanz-Attributen.
    static constexpr bool kUseFarPoolMDI = true;

    // Vereinheitlichte Dichte-Quelle (Density-Pyramide): true ⇒ Welten nutzen
    // setTerrain(TerrainDensityFn); Nahband-Voxel UND Fernband-Meshes kommen
    // beide aus densityFn_. false ⇒ alter Spalten-Pfad (heightGen_) —
    // A/B-Toggle, bis die Migration abgenommen ist (danach entfällt der alte Pfad).
    static constexpr bool kUseUnifiedDensity = true;

    // Occlusion-Culling (Region-Queries, nur Nahband bis fullVoxelRadiusChunks_).
    // Laufzeit-Toggle: Taste O — Diagnose: Löcher, die mit O verschwinden, sind
    // Verdeckungs- und keine Streaming-Fehler.
    static constexpr bool kUseOcclusionCulling = true;
    std::atomic<bool> occlusionEnabled_{kUseOcclusionCulling};

    // Fog-Farbe ≈ Skybox-Horizont (nach Auge tunen).
    glm::vec3 fogColor_{0.62f, 0.70f, 0.80f};

    // Camera-following chunk streaming: worlds set this generator (fills a new chunk's
    // blocks from its coords); updateTerrain streams chunks in/out around the camera.
    // Empty = no streaming (world loads chunks manually).
    // Bevorzugt: setTerrain() nutzen — das leitet chunkGen_ aus der Spaltenfunktion ab
    // UND aktiviert das Fernband. chunkGen_ direkt setzen = Legacy-manuell (kein Fernband).
    std::function<void(Chunk&)> chunkGen_;
    // Requests sind seit der Worker-Generierung billig (kein Fill/Snapshot auf
    // dem Update-Thread) → Budget großzügiger als früher (64).
    int streamBudgetPerTick_ = 128; // max new chunks requested per update tick

    // Bewegungs-Prefetch: Stream-Zentrum wird um bis zu kPrefetchMaxChunks in
    // Flugrichtung vorgezogen (Offset ≈ Velocity · kPrefetchSeconds). Der
    // Unload-Radius in updateTerrain ist entsprechend erweitert.
    static constexpr float kPrefetchSeconds   = 1.5f;
    static constexpr int   kPrefetchMaxChunks = 6;
    glm::vec3 prevCamPos_{0.f}; // Update-Thread: Positions-Delta → Velocity

    // Terrain als reine Spaltenfunktion (siehe TerrainSource.h). Nahband-Voxel und
    // Fernband-Meshes werden beide daraus erzeugt → Bänder stimmen per Konstruktion überein.
    TerrainColumnFn heightGen_;

    // Setzt heightGen_ und leitet chunkGen_ daraus ab (ein Eintrittspunkt für Welten).
    void setTerrain(TerrainColumnFn fn);

    // Füllt einen Chunk voxelweise aus der Spaltenfunktion (Nahband-Erzeuger).
    static void fillChunkFromColumns(Chunk& chunk, const TerrainColumnFn& col);

    // Terrain als reine 3D-Dichtefunktion (siehe TerrainSource.h) — die
    // vereinheitlichte Quelle der Density-Pyramide: Nahband-Voxel
    // (fillChunkFromDensity) und Fernband-Meshes (densityColumn im Mesher)
    // stammen beide hieraus. Loaderloop zeigt auf dieses stabile Member.
    TerrainDensityFn densityFn_;

    // Setzt densityFn_ und leitet chunkGen_ daraus ab (Dichte-Eintrittspunkt).
    void setTerrain(TerrainDensityFn fn);

    // Füllt einen Chunk aus der Dichtefunktion: dünner Wrapper über
    // densityFillBlocks (nur noch Legacy-/Paritäts-Pfad; live generiert der
    // Loader-Worker via requestChunkGenerate).
    static void fillChunkFromDensity(Chunk& chunk, const TerrainDensityFn& fn, int lattice);

    // Per-Frame-Byte-Budget für Chunk-GPU-Uploads (0 = unbegrenzt) — verhindert
    // Frame-Spikes, wenn viele Meshes gleichzeitig fertig werden.
    size_t gpuUploadBudgetBytes_ = 6 * 1024 * 1024;

    bool oPrevRaw_ = false;   // O edge detection (render thread only)
    unsigned farTick_ = 0;    // updateFarTiles-Kadenz (jeder 4. Update-Tick)
    unsigned updateTick_ = 0; // Tick-Slicing der Nahband-Vollscans (updateTerrain)
};


#endif //GAME_ENGINE_TERRAINWORLD_H
