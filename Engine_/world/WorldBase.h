//
// Created by Konstantin on 18.05.2026.
//

#ifndef GAME_ENGINE_WORLDBASE_H
#define GAME_ENGINE_WORLDBASE_H
#include "core/Camera.h"
#include "ecs/EcsDatenbank.h"
#include "Render/Window.h"
#include "Resources/InputManager.h"
#include "core/GameLoop.h"
#include "core/SnapshotBuilder.h"
#include "ecs/ecs_rendersnapshot.h"
#include "render/render_drawEntities.h"
#include "render/Skybox.h"
#include "world/ChunkManager.h"
#include "world/BlockLib.h"
#include "world/GameConfig.h"
#include "world/TerrainSource.h"
#include <atomic>
#include <memory>

#include "ecs/ecs_gravity.h"


class WorldBase {
public:
    WorldBase(Window &window);

    void setWorldChangeCallback(std::function<void(WorldBase *base)> cb) {
    //    onWorldChange = std::move(cb);
    }

    void requestStop(); // Update-Thread stoppen signalisieren
    void waitForStop(); // warten bis Update-Thread fertig ist
    void stop();        // beides zusammen

    virtual ~WorldBase();



    virtual void setUpWorld();

    void startUpdateLoop();

    void forceLoad();

    // Blockierendes Start-Preload: pumpt Streaming/Meshing/Commit auf dem
    // Setup-Thread und lädt alles VOR dem ersten Frame auf die GPU. Nur vor
    // startUpdateLoop() aufrufen (chunkManager_ noch single-threaded, GL-Kontext
    // gehört dem Main-Thread). radiusChunks <= 0 = aus.
    void waitForLoadedChunks(int radiusChunks);


    //update
    virtual void onUpdate(float deltaTime);

    //render
    virtual void onRender(double deltaTime);

    // R-key reload: regenerate all chunk meshes / reload the chunk scene.
    virtual void reload();

    void updateLoader(); // Todo loaderSystem



    void manageUpdate(float deltaTime);
    void manageRender(double deltaTime);
protected:
    Window &window;
    ecs::EcsDatenbank ecs_datenbank;
    InputManager inputManager;

    std::unique_ptr<GameLoop> updateLoop; // Update-Schleife für diese Welt
    Camera camera;

    flecs::world world;
    std::vector<std::unique_ptr<ME_Plugin>> plugins;


    render::render_drawEntities renderDrawEntitiesObjekt;

    SnapshotBuilder<RenderSnapshot> renderSnapShot;

    std::vector<LoadResult> readyCpuResults_;

    ChunkManager chunkManager_;
    BlockLib     blockLib_;
    Skybox       skybox_;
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

    // Fog-Farbe ≈ Skybox-Horizont (nach Auge tunen). Start/End werden in currentFog()
    // aus renderDistanceChunks_ abgeleitet — zentral, damit End unter der Far-Plane bleibt.
    glm::vec3 fogColor_{0.62f, 0.70f, 0.80f};

    render::FogParams currentFog() const {
        render::FogParams fog;
        fog.color = fogColor_;
        fog.end   = renderDistanceChunks_ * CHUNK_SIZE * 0.95f; // < Far-Plane (rd+2)*16*1.5
        fog.start = 0.6f * fog.end;
        return fog;
    }

    // Camera-following chunk streaming: worlds set this generator (fills a new chunk's
    // blocks from its coords); manageUpdate streams chunks in/out around the camera.
    // Empty = no streaming (world loads chunks manually).
    // Bevorzugt: setTerrain() nutzen — das leitet chunkGen_ aus der Spaltenfunktion ab
    // UND aktiviert das Fernband. chunkGen_ direkt setzen = Legacy-manuell (kein Fernband).
    std::function<void(Chunk&)> chunkGen_;
    // Requests sind seit der Worker-Generierung billig (kein Fill/Snapshot auf
    // dem Update-Thread) → Budget großzügiger als früher (64).
    int streamBudgetPerTick_ = 128; // max new chunks requested per update tick

    // Bewegungs-Prefetch: Stream-Zentrum wird um bis zu kPrefetchMaxChunks in
    // Flugrichtung vorgezogen (Offset ≈ Velocity · kPrefetchSeconds). Der
    // Unload-Radius in manageUpdate ist entsprechend erweitert.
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

    // Füllt einen Chunk aus der Dichtefunktion: Gitter-Sampling (lattice Blöcke
    // Abstand, trilinear in float interpoliert, Schwellwert > 0 danach) plus ein
    // Exakt-Sample pro Spalte für den autoritativen Top-Block. lattice = 1 ⇒
    // exakt pro Voxel (Paritätspfad). Läuft auf dem Update-Thread (requestChunkLoad).
    static void fillChunkFromDensity(Chunk& chunk, const TerrainDensityFn& fn, int lattice);

    // Per-Frame-Byte-Budget für Chunk-GPU-Uploads (0 = unbegrenzt) — verhindert
    // Frame-Spikes, wenn viele Meshes gleichzeitig fertig werden.
    size_t gpuUploadBudgetBytes_ = 6 * 1024 * 1024;

    std::atomic<bool> mouseFree_{false}; // X toggles cursor capture / camera control
    bool xPrevRaw_ = false;              // X edge detection (render thread only)
    bool oPrevRaw_ = false;              // O edge detection (render thread only)
    unsigned farTick_ = 0;               // updateFarTiles-Kadenz (jeder 4. Update-Tick)
    unsigned updateTick_ = 0;            // Tick-Slicing der Nahband-Vollscans (manageUpdate)


    void addPlugin(std::unique_ptr<ME_Plugin> plugin);
};


#endif //GAME_ENGINE_WORLDBASE_H
