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

    // Update-Thread: sind alle Chunks im aktuellen Nahband-Umkreis der Kamera
    // fertig geladen? Dünner Wrapper über ChunkManager::loadStatus mit dem
    // Radius, den updateTerrain auch zum Streamen benutzt. NUR vom Update-Thread
    // aufrufen (liest chunks_ und die Kameraposition ohne Lock).
    bool allChunksLoaded() const;
    ChunkManager::LoadStatus chunkLoadStatus() const;
    // Nicht blockierende Abfrage für das laufende Streaming. Auf dem Update-Thread
    // aufrufen; true bedeutet, dass alle aktuell angeforderten Chunks fertig
    // generiert/gemesht und ihre GPU-Uploads abgeschlossen sind.
    bool areStreamedChunksReady() const;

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
        // Standard: aus der Renderdistanz ableiten (altes Verhalten). Explizite
        // fogStart/EndChunks (game.json) ziehen den Nebel nach innen, um das
        // Fernfeld härter über Fog/Aerial zu maskieren, wenn die Renderdistanz
        // weit über die Nah-Übergänge hinaus geschoben wird ("Distanz zuerst").
        fog.end   = config_.fogEndChunks   >= 0.f ? config_.fogEndChunks   * CHUNK_SIZE
                                                  : renderDistanceChunks_ * CHUNK_SIZE * 0.95f;
        fog.start = config_.fogStartChunks >= 0.f ? config_.fogStartChunks * CHUNK_SIZE
                                                  : 0.6f * fog.end;
        if (fog.start >= fog.end) fog.start = 0.6f * fog.end; // degenerierte Reihenfolge abfangen

        // Haze-Vorstufe (fogHazeMax > 0): Dunstschleier über dem groben LOD ab
        // dem Nahband-Rand. Defaults relativ zum Voxel-Radius, damit die Stufe
        // genau dort liegt, wo das texturierte Band in Flat-Farbe übergeht.
        fog.hazeMax = config_.fogHazeMax;
        if (fog.hazeMax > 0.f) {
            const float fullR = static_cast<float>(fullVoxelRadiusChunks_);
            fog.hazeStart = (config_.fogHazeStartChunks >= 0.f ? config_.fogHazeStartChunks
                                                               : 0.8f * fullR) * CHUNK_SIZE;
            fog.hazeEnd   = (config_.fogHazeEndChunks   >= 0.f ? config_.fogHazeEndChunks
                                                               : 2.0f * fullR) * CHUNK_SIZE;
            // Degenerierte/verkehrte Rampen abfangen: Haze liegt VOR dem Horizont-Fog.
            fog.hazeEnd   = std::min(fog.hazeEnd, fog.end);
            if (fog.hazeStart >= fog.hazeEnd) fog.hazeStart = 0.5f * fog.hazeEnd;
        }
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

    // LOD-Cross-Fade (Nahband, Alpha): ein diskreter LOD-Swap wird für
    // lodFadeSeconds überblendet statt in einem Frame getauscht. Laufzeit-Toggle: Taste L.
    static constexpr bool kUseLodCrossFade = true;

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
    // Unload-Radius in updateTerrain ist entsprechend erweitert — die Marge
    // fullR + 2 + kPrefetchMaxChunks muss unter renderDistance bleiben.
    static constexpr float kPrefetchSeconds   = 2.0f;
    static constexpr int   kPrefetchMaxChunks = 10;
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
    TerrainBlockVolumeFn blockVolumeFn_;

    // Setzt densityFn_ und leitet chunkGen_ daraus ab (Dichte-Eintrittspunkt).
    void setTerrain(TerrainDensityFn fn, TerrainBlockVolumeFn blockVolumeFn = {});

    // Füllt einen Chunk aus der Dichtefunktion: dünner Wrapper über
    // densityFillBlocks (nur noch Legacy-/Paritäts-Pfad; live generiert der
    // Loader-Worker via requestChunkGenerate).
    static void fillChunkFromDensity(Chunk& chunk, const TerrainDensityFn& fn, int lattice,
                                     const TerrainBlockVolumeFn& blockVolumeFn = {});

    // Per-Frame-Byte-Budget für Chunk-GPU-Uploads (0 = unbegrenzt) — verhindert
    // Frame-Spikes, wenn viele Meshes gleichzeitig fertig werden.
    size_t gpuUploadBudgetBytes_ = 6 * 1024 * 1024;

    bool oPrevRaw_ = false;   // O edge detection (render thread only)
    bool lPrevRaw_ = false;   // L edge detection (LOD-Cross-Fade-Toggle, render thread only)
    bool zPrevRaw_ = false;   // Z edge detection (Reverse-Z-Toggle, render thread only)
    bool mPrevRaw_ = false;   // M edge detection (MSAA-Toggle, render thread only)
    bool msaaOn_   = true;    // MSAA an/aus (Default-FB ist multisampled; Taste M)

    // ── Bauen/Abbauen (Update-Thread) ────────────────────────────────────────
    // Raycast aus der Kamera: Linksklick = abbauen, Rechtsklick = setzen,
    // Tasten 1..9 wählen den Blocktyp. setBlock schreibt immer in den EditStore,
    // die Änderung überlebt damit Unload/Neugenerierung und den Neustart.
    void handleBlockEditInput();
    BlockId selectedBlock_ = 1;               // aktiver Bau-Block (0 wäre Luft)
    static constexpr float kEditReach = 6.0f; // Reichweite in Blöcken
    // ── Einheitliche Distanz-Reihenfolge Nah-/Fernband ──────────────────────
    // Nah- und Fernband liefen als zwei unabhängige Ring-Scans nebeneinander:
    // ein Fern-Tile in 90 Chunks Entfernung konnte angefordert (und, weil es nur
    // eine Heightmap ist, auch fertig) sein, während 20 Chunks vor der Kamera
    // noch Voxel-Chunks fehlten. Jetzt kaskadiert es strikt nach Distanz:
    // Nahband → Fern-Tiles → Fern-Regionen. Jede Stufe kommt erst dran, wenn die
    // davor in diesem Tick nichts Neues mehr anzufordern hatte.
    int  nearStreamCreated_ = 0; // Rückgabe des letzten Nahband-Ringscans
    int  farStarveTicks_    = 0; // Ticks, die das Fernband deswegen ausgesetzt hat
    // Verhungerungs-Schutz: bei Dauerflug findet das Nahband an der Vorderkante
    // IMMER neue Zellen, das Fernband käme sonst nie dran und der Horizont
    // bliebe leer. Nach so vielen ausgesetzten Ticks darf es einmal durch.
    static constexpr int kFarStarveLimit = 8;

    unsigned farTick_ = 0;    // updateFarTiles-Kadenz (jeder 4. Update-Tick)
    unsigned updateTick_ = 0; // Tick-Slicing der Nahband-Vollscans (updateTerrain)

    // ── Konsolen-Report des Ladezustands (Update-Thread) ─────────────────────
    // Gibt den Wechsel „lädt“ ⇄ „fertig“ aus und dazwischen den Fortschritt,
    // aber nur wenn sich etwas geändert hat — sonst flutet es bei 120 Hz.
    void reportChunkLoadState(int camCX, int camCZ, int radius);
    int  loadReportReady_ = -1;    // zuletzt gemeldete ready-Zahl (-1 = nie gemeldet)
    bool loadReportDone_  = false; // zuletzt gemeldeter complete()-Zustand
};


#endif //GAME_ENGINE_TERRAINWORLD_H
