#pragma once
#include <array>
#include <atomic>
#include <memory>
#include <unordered_map>
#include <unordered_set>
#include <cstdint>
#include <climits>
#include <cstddef>
#include <vector>
#include <algorithm>
#include <cstdlib>
#include <cmath>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include "Chunk.h"
#include "BlockLib.h"
#include "EditStore.h"
#include "loading/LoadTypes.h"
#include "../loading/Loaderloop.h"
#include "render/FogParams.h"
#include "render/ColliderDebug.h"

class Camera;
class Window;

class ChunkManager {
public:
    // Request mesh build for a chunk at (cx, cz). fillFn populates block data.
    // fillFn: callable(Chunk&) — runs on the calling thread before enqueueing.
    template<typename FillFn>
    void requestChunkLoad(int cx, int cz, int lod, FillFn fillFn);

    // Update thread: camera-following streaming. Requests any not-yet-loaded chunk
    // within Chebyshev `radius` of (camCX, camCZ), nearest ring first, each filled by
    // gen(Chunk&) at its distance LOD. At most `maxNewPerCall` new chunks per call so
    // a large radius doesn't spike one tick. Returns how many were newly requested.
    template<typename GenFn>
    int streamAround(int camCX, int camCZ, int radius, int maxNewPerCall, GenFn gen);

    // Re-enqueue mesh build for a chunk that already has block data.
    // Returns true if the build was actually enqueued (false on cap/no chunk).
    bool requestMeshRebuild(int cx, int cz, int lod, bool highPriority = false);

    // Worker-Generierung (Density-Pyramide): Chunk anlegen + Generate-Request
    // einreihen (highPriority, kein Fill/Snapshot auf dem Update-Thread) —
    // der Worker füllt aus Loaderloop::densityFn_, der Commit übernimmt die
    // Blöcke. false bei in-flight oder vollem Loader-Cap.
    bool requestChunkGenerate(int cx, int cz, int lod, int lattice);

    // Ring-Streaming über Generate-Requests (Ersatz für streamAround im
    // Dichte-Pfad). Returns Anzahl neu angeforderter Chunks.
    // fwdX/fwdZ = Kamera-Blickrichtung in XZ (normalisiert; 0/0 = aus): fehlende
    // Zellen im Blickkegel werden über ALLE Ringe zuerst angefordert, der Rücken
    // danach — das Sichtfeld füllt sich statt eines Kreises um die Kamera.
    int streamAroundGenerate(int camCX, int camCZ, int radius, int maxNewPerCall,
                             int lattice, float fwdX = 0.f, float fwdZ = 0.f);

    // Called from updateLoader() (update thread): commit chunk results, enqueue GPU uploads,
    // and re-enqueue dirty chunk rebuilds at their distance-based LOD.
    void commitChunkResults(std::vector<LoadResult>& results, int camCX, int camCZ,
                            int fullRadius);
    // Update-thread query: true when every currently tracked near/far chunk request
    // has committed, no tracked chunk is dirty/in-flight, and all chunk GPU uploads
    // have completed. Chunks that the streaming scan has not requested yet are not
    // included.
    bool areStreamedChunksReady() const;
    // Update-Thread-Abfrage für chunkgebundene Inhalte. Ein Chunk ist bereit,
    // wenn sein Mesh hochgeladen wurde und gerade kein Neuaufbau läuft.
    bool isChunkReady(int cx, int cz) const {
        const int64_t chunkKey = key(cx, cz);
        const auto found = chunks_.find(chunkKey);
        return found != chunks_.end() && !inFlight_.count(chunkKey) &&
               !found->second->isDirty() && found->second->uploadedLod >= 0;
    }
    // budget = max. Re-Mesh-Enqueues pro Aufruf (< 0 = unbegrenzt). Der Live-Pfad
    // deckelt (rebuildAll/Nachbar-Dirty darf nicht in EINEM Tick den Loader fluten
    // → Worker-/Upload-Burst); der Preload lässt unbegrenzt konvergieren.
    void checkDirtyChunks(int camCX, int camCZ, int budget = -1);

    // Update thread: rebuild already loaded chunks when camera distance crosses
    // an LOD band, with hysteresis to avoid toggling around its boundary.
    void updateChunkLods(int camCX, int camCZ);

    // Map a Chebyshev distance (in chunks) to a build LOD. Nearer = finer.
    int desiredLodForDistance(int dist) const;

    // LOD-Band-Obergrenzen aus game.json (vor startUpdateLoop setzen — die
    // Streaming-Seite läuft ausschließlich auf dem Update-Thread).
    void setLodBands(const std::array<int, 5>& bands) { lodBands_ = bands; }
    // Geomorph-Zone vor der Übernahme durch die gebündelten LOD-7-Regionen.
    void setFarMorphBand(int fullRadius, int bandChunks) {
        fullVoxelRadiusChunks_ = std::max(0, fullRadius);
        farMorphBandChunks_ = std::max(1, bandChunks);
    }
    // Retain the configured density lattice as the minimum source step for LOD
    // surfaces and subsequent edit/LOD remeshes.
    void setDensityLattice(int lattice) { densityLattice_ = std::clamp(lattice, 1, 8); }
    // Camera-relative curvature for terrain shaders; 0 disables the effect.
    void setTerrainCurvature(float v) { terrainCurvature_ = std::clamp(v, 0.f, 0.05f); }

    // Mip-LOD-Bias des Nahband-Textur-Samplers (Anti-Moiré). Vor dem ersten Draw
    // aus game.json setzen; chunkSampler() liest ihn bei der (lazy) Erzeugung.
    static void setChunkTextureLodBias(float bias);

    // ── Textur → Flat-Farbe überblenden (Anti-Pop an der LOD-Bandgrenze) ───
    // Ab lodBands[2] wechselt ein Chunk vom texturierten in den flat-gefärbten
    // Mesh-Bucket (uRenderMode 0 → 1). Der Shader mischt schon davor auf exakt
    // die Palette-Farbe des Flat-Pfads, sodass an der Grenze selbst nichts mehr
    // springt; TerrainWorlds mit Höhen-/Dichtequelle nutzen dort den adaptiven
    // Heightfield-Mesher statt buildMerged.
    // pct = Startpunkt des Fensters als Anteil der Bandgrenze (0..1); >= 1
    // schaltet die Überblendung ab (altes Verhalten).
    static void setTextureFadePct(float pct);

    // Anteil der Renderdistanz, der tatsächlich GEZEICHNET wird (0..1]. Geladen,
    // gemesht und auf der GPU gehalten wird weiterhin der volle Radius — nur das
    // äußerste Stück bleibt ungezeichnet. Dadurch ist der Ring, der beim
    // Vorwärtsfliegen sichtbar wird, längst fertig, statt genau an der Sichtgrenze
    // aufzutauchen. 1.0 = altes Verhalten (zeichnen bis zur Ladegrenze).
    static void setDrawDistanceFactor(float f);

    // ── Fernband (Phase 2) — Heightmap-Tiles ohne Chunk-Objekt ──────────────
    // Update-Thread: fehlende Fern-Tiles im Band (fullRadius, farRadius] anfordern.
    // Läuft Ring-PERIMETER mit persistentem Cursor ab (kein Boxfilter — der wäre
    // bei großen Radien O(r³) pro Durchlauf). Returns Anzahl neuer Requests.
    int streamFarAround(int camCX, int camCZ, int fullRadius, int farRadius, int maxNewPerCall);

    // Update-Thread: Fern-Tiles aufräumen, LOD-Wechsel und invalidierte Tiles neu bauen.
    void updateFarTiles(int camCX, int camCZ, int fullRadius, int farRadius, int budget);

    // Fern-LOD: Chunk-Tiles folgen den Stufen 4–6; jenseits des chunk-granularen
    // Rings übernehmen die gebündelten Region-Tiles mit LOD 7.
    int desiredFarLodForDistance(int dist, int fullRadius) const;

    // ── Fern-Regionen (Phase 3) — 1 Mesh pro 8×8-Region jenseits des Chunk-Tile-Rings ──
    // Zonen (Chebyshev in Chunks): [0, fullR] Voxel; (fullR, farChunkRadius] Chunk-Tiles
    // (Basis-LOD, region-aligned gecappt); Regionen mit dR >= farRegionInnerRadius:
    // Region-Tiles. Grenzregionen bleiben chunk-granular — deren lod-7-Chunk-Tiles sind
    // pixel-identisch zu Region-Tile-Zellen (gleiches 16er-Raster, gleiche Höhen).
    // Breite des chunk-granularen Fernband-Rings. JEDES Tile darin ist ein
    // eigener Sub-Draw; dahinter zeichnet EIN glMultiDrawElementsIndirect die
    // ganzen Region-Tiles. Schmaler = deutlich weniger Draw-Calls (die Ringfläche
    // wächst mit dem Radius), aber die gröberen 16-Block-Zellen der Region-Tiles
    // beginnen früher. Der innerR-Beweis unten gilt für jede Breite.
    static void setFarChunkBand(int chunks) { s_farChunkBand_ = std::max(0, chunks); }
    static int farChunkRadius(int fullRadius)       { return fullRadius + s_farChunkBand_; }
    // Beweis innerR: nächster Chunk einer dR-Region ist >= dR*8-7; bei dR = innerR ist
    // das > farChunkRadius für JEDE Kameraposition innerhalb ihrer Region.
    static int farRegionInnerRadius(int fullRadius) { return (farChunkRadius(fullRadius) + 7) / 8 + 1; }

    // Update-Thread: fehlende Fern-Region-Tiles anfordern (Ring-Cursor in REGION-Koords).
    int streamFarRegionsAround(int camCX, int camCZ, int fullRadius, int renderDistance,
                               int maxNewPerCall);

    // Update-Thread (jeder 4. Tick, versetzt zu updateFarTiles): Fern-Regionen aufräumen,
    // Chunk-Tile-Übernahme steuern (D2/D3) und rebuildAll-Re-Requests budgetieren.
    void updateFarRegions(int camCX, int camCZ, int fullRadius, int renderDistance, int budget);

    // Von WorldBase pro Tick gesetzt (D6): Region-Tiles nur, wenn Region-Rendering an
    // ist UND das Fernband über den Chunk-Tile-Ring hinausreicht.
    void setRegionFarActive(bool on) { regionFarActive_ = on; }

    // Bandgrößen für das Render-Thread-Log (WorldBase drawstats-Zeile).
    std::atomic<int> statNearChunks_{0};
    std::atomic<int> statFarTiles_{0};
    std::atomic<int> statFarRegions_{0};

    // Called from manageRender() (render thread): draw chunks within the camera
    // frustum. Iterates MeshLibrary::chunkMeshes_ only — no access to chunks_ map
    // (no race). renderDistance (chunks, Chebyshev) bounds which GPU meshes are kept;
    // meshes beyond it are released here (render-thread-only GL).
    // occlusionRadius: Regionen bis zu dieser Chebyshev-Distanz bekommen Occlusion-
    // Queries (teures Nahband); dahinter wird immer gezeichnet — Queries gegen die
    // grobe LOD-Geometrie davor erzeugen sonst Silhouetten-Löcher. < 0 = Occlusion
    // komplett aus (O-Toggle, Diagnose). Wirkt nur im Region-Pfad.
    void drawChunks(Camera& cam, const Window& win, const BlockLib& blockLib, int renderDistance,
                    int occlusionRadius, const render::FogParams& fog);

    // Called from manageUpdate() (update thread): drop block data + bookkeeping for
    // chunks whose Chebyshev distance to (camCX, camCZ) exceeds renderDistance.
    void unloadDistantChunks(int camCX, int camCZ, int renderDistance);

    // ── Ladezustand des Nahbands (Update-Thread) ────────────────────────────
    // Momentaufnahme: wie viele der Chunks, die im Umkreis geladen sein SOLLEN,
    // sind es auch wirklich. Jede Zelle im Chebyshev-Quadrat [camC±radius] wird
    // genau einem Zähler zugeordnet (expected == ready+missing+inFlight+dirty+wrongLod).
    struct LoadStatus {
        int radius   = 0;
        int expected = 0; // (2*radius+1)² — alle Zellen, die geladen sein sollen
        int ready    = 0; // fertig: Blöcke da, Mesh committed, LOD passt, nicht dirty
        int missing  = 0; // kein Chunk-Objekt ODER angelegt, aber nie gemesht
        int inFlight = 0; // Request liegt beim Loader-Worker
        int dirty    = 0; // wartet auf Re-Mesh (Edit / Nachbar-Cull)
        int wrongLod = 0; // gemesht, aber LOD-Band passt nicht → Rebuild steht an
        // Fertige Meshes, die noch auf die GPU warten. GLOBAL, also inklusive
        // Fernband-Tiles — solange etwas hochlädt, steht das Bild noch nicht.
        std::size_t pendingUploads = 0;
        // Rein informativ: das Fernband besteht aus Heightmap-Tiles, nicht aus
        // Voxel-Chunks, und geht deshalb NICHT in complete() ein.
        int farTilesInFlight   = 0;
        int farRegionsInFlight = 0;

        // "Alles im Umkreis geladen" — kein Chunk fehlt, keiner ist in Arbeit,
        // und nichts hängt mehr in der Upload-Warteschlange.
        bool complete() const { return ready == expected && pendingUploads == 0; }
    };

    // Update-Thread only (liest chunks_/inFlight_/farState_). radius = Nahband-
    // Radius (in Chunks), üblicherweise min(fullVoxelRadius, renderDistance).
    LoadStatus loadStatus(int camCX, int camCZ, int radius) const;

    // Kurzform von loadStatus(...).complete() für Aufrufer ohne Zählerbedarf.
    bool allChunksLoaded(int camCX, int camCZ, int radius) const {
        return loadStatus(camCX, camCZ, radius).complete();
    }

    // Modify a block in world coordinates. Der Edit wird IMMER im EditStore
    // festgehalten (überlebt Unload/Neugenerierung und gilt auch außerhalb des
    // Nahbands); ein geladener Chunk wird zusätzlich sofort re-gemesht.
    void setBlock(int wx, int wy, int wz, int blockId, uint8_t blockVolume = 0xFF);

    // Update-Thread: Zugriff auf die Spieler-Deltas (Persistenz-Layer, Fern-Builds).
    EditStore&       editStore()       { return editStore_; }
    const EditStore& editStore() const { return editStore_; }

    // Mark every loaded chunk dirty so checkDirtyChunks() re-meshes them (reload).
    void rebuildAll();

    // Drop all chunks + in-flight bookkeeping (full reload). GPU meshes are replaced
    // once the re-created chunks re-mesh, so no separate GPU clear is needed here.
    void clearAll();

    Chunk* getChunk(int cx, int cz);

    // Update-Thread: Block in Weltkoordinaten lesen. 0 = Luft ODER nicht geladen
    // (jenseits des Nahbands gibt es keine Voxel) — für Raycast/Kollision gedacht.
    int getBlockWorld(int wx, int wy, int wz);
    // Update-Thread: 2×2×2-Unterblockmaske eines Weltblocks. Nicht geladene
    // Chunks liefern 0 (keine belegten Teilwürfel).
    uint8_t getBlockVolumeWorld(int wx, int wy, int wz);

    // Update-Thread: baut Debug-AABBs der belegten Teilwürfel im Kamerabereich.
    void collectColliderDebugBoxes(const glm::vec3& center, int radius,
                                   std::vector<ColliderDebugBox>& out);

    // Update-Thread: Voxel-Raycast (Amanatides-Woo) für Bauen/Abbauen.
    // Läuft entlang dir bis maxDist Blöcke. true = Treffer; out[XYZ] = getroffener
    // Block, outN[XYZ] = Normale der getroffenen Fläche (Platzierungsposition =
    // Treffer + Normale). outDistance ist optional die Entfernung zum Treffer.
    // Trifft nur echte Voxel, also nur im Nahband.
    bool raycastBlock(const glm::vec3& origin, const glm::vec3& dir, float maxDist,
                      int& outX, int& outY, int& outZ,
                      int& outNX, int& outNY, int& outNZ,
                      float* outDistance = nullptr);

private:
    static int64_t key(int cx, int cz) {
        return (static_cast<int64_t>(cx) << 32) | static_cast<uint32_t>(cz);
    }

    // Cross-chunk culling helpers (update thread only — touch chunks_).
    NeighborMasks gatherNeighborMasks(int cx, int cz);
    uint8_t gatherTerrainTransitionMask(int cx, int cz, int lod);
    void markNeighborsDirty(int cx, int cz);

    // Region-Batching-Pfad (RegionMeshStore::enabled()): ein MultiDraw pro
    // Region-Bucket + eine Occlusion-Query pro Region statt pro Chunk.
    void drawChunksRegions(Camera& cam, const Window& win, const BlockLib& blockLib,
                           int renderDistance, int occlusionRadius,
                           const render::FogParams& fog);

    // Fernband-Tile: nur Bookkeeping, kein Blockspeicher (~10 Bytes statt 32 KB).
    // Ownership-Regel: farState_ enthält NIE Keys, die in chunks_ liegen — das
    // Nahband besitzt seinen Slot exklusiv (verhindert Upload-Rennen am Bandrand).
    struct FarTile {
        int8_t  lod        = -1;
        bool    inFlight   = false;
    };
    bool enqueueFarRequest(int cx, int cz, int lod);

    // Fern-Region-Tile (Phase 3), Update-Thread only. Lebenslauf:
    // Requested/Live → takeover (Region rückt in die Chunk-Zone) → alle 64 Chunk-Keys
    // committed + kurze Upload-Karenz → leerer regionTile-Upload gibt den GPU-Slot
    // frei (D2: Chunk-Uploads fassen den FarRegion-Bucket NIE an) → erase.
    struct FarRegionTile {
        bool    inFlight     = false;
        bool    dirty        = false; // rebuildAll → budgetierter Re-Request
        bool    takeover     = false;
        uint8_t releaseDelay = 0;     // Karenz-Pässe, bis Chunk-Uploads sicher auf der GPU sind
    };
    bool enqueueFarRegionRequest(int rx, int rz);

    std::unordered_map<int64_t, std::unique_ptr<Chunk>> chunks_;
    // Spieler-Deltas, unabhängig von der Chunk-Lebensdauer (Update-Thread only).
    EditStore editStore_;
    std::unordered_set<int64_t> inFlight_;
    std::unordered_map<int64_t, FarTile> farState_; // Update-Thread only
    std::unordered_map<int64_t, FarRegionTile> farRegionState_; // Update-Thread only

    // Ring-Scan-Cursor von streamFarAround (persistiert über Ticks; Reset bei
    // Kamera-Chunk-Wechsel oder clearAll).
    int farScanRing_  = -1;
    int farScanCamCX_ = INT_MIN;
    int farScanCamCZ_ = INT_MIN;

    // Ring-Scan-Cursor von streamFarRegionsAround (REGION-Koordinaten).
    int farRegionScanRing_  = -1;
    int farRegionScanCamRX_ = INT_MIN;
    int farRegionScanCamRZ_ = INT_MIN;

    bool regionFarActive_ = false; // s. setRegionFarActive

    // uTexFade-Uniform: x = Startdistanz in Blöcken, y = 1/(Ende-Start). Ende ist
    // die LOD3→LOD4-Bandgrenze (lodBands_[2]), ab der der Flat-Bucket übernimmt.
    glm::vec2 texFadeParams() const;
    glm::vec2 lodMorphRangeChunks(int boundaryIndex) const;
    glm::vec2 farMorphRangeChunks(const glm::vec3& camPos) const {
        const int innerR = farRegionInnerRadius(fullVoxelRadiusChunks_);
        const int regionMinCX = (static_cast<int>(std::floor(camPos.x / CHUNK_SIZE)) >> 3) * 8;
        const int regionMinCZ = (static_cast<int>(std::floor(camPos.z / CHUNK_SIZE)) >> 3) * 8;
        const float offsetX = camPos.x / static_cast<float>(CHUNK_SIZE) - regionMinCX;
        const float offsetZ = camPos.z / static_cast<float>(CHUNK_SIZE) - regionMinCZ;
        const float edgeX = std::min(innerR * 8.0f - offsetX,
                                     (innerR - 1) * 8.0f + offsetX);
        const float edgeZ = std::min(innerR * 8.0f - offsetZ,
                                     (innerR - 1) * 8.0f + offsetZ);
        const float end = std::max(1.0f, std::min(edgeX, edgeZ));
        return {std::max(0.0f, end - static_cast<float>(farMorphBandChunks_)), end};
    }

    // LOD-Band-Obergrenzen (Distanz-Chebyshev) für LOD 0/1/3/4/5; dahinter LOD 6.
    std::array<int, 5> lodBands_{2, 5, 9, 15, 21};
    int fullVoxelRadiusChunks_ = 24;
    int farMorphBandChunks_ = 8;
    int densityLattice_ = 4;
    float terrainCurvature_ = 0.01f;

    // s. setFarChunkBand — static, weil farChunkRadius/farRegionInnerRadius
    // static sind (TerrainWorld ruft sie ohne Instanz).
    static inline int s_farChunkBand_ = 24;
};

template<typename FillFn>
void ChunkManager::requestChunkLoad(int cx, int cz, int lod, FillFn fillFn) {
    int64_t k = key(cx, cz);
    if (!chunks_.count(k))
        chunks_[k] = std::make_unique<Chunk>(cx, cz);

    Chunk& chunk = *chunks_[k];
    fillFn(chunk);

    // A new/filled chunk changes the boundary for its neighbours → re-cull them.
    markNeighborsDirty(cx, cz);

    if (inFlight_.count(k)) return;

    LoadRequest req;
    req.chunkRequest = ChunkLoadRequest{
        cx, cz, lod, false,
        chunk.blocks
    };
    if (lod <= ChunkMesher::volumeMaxLod()) // s. requestMeshRebuild
        req.chunkRequest->blockDataCopy = chunk.blockData;
    req.chunkRequest->neighbors = gatherNeighborMasks(cx, cz);
    req.chunkRequest->terrainTransitionMask = gatherTerrainTransitionMask(cx, cz, lod);
    if (Loaderloop::enqueue_request(req)) {
        inFlight_.insert(k);
        chunk.clearDirty();
    }
    // else: in-flight cap reached → leave chunk dirty so checkDirtyChunks() retries it
    //       once the loader drains (otherwise the request is silently dropped).
}

template<typename GenFn>
int ChunkManager::streamAround(int camCX, int camCZ, int radius, int maxNewPerCall, GenFn gen) {
    int created = 0;
    for (int r = 0; r <= radius && created < maxNewPerCall; ++r) {
        for (int dz = -r; dz <= r && created < maxNewPerCall; ++dz) {
            for (int dx = -r; dx <= r && created < maxNewPerCall; ++dx) {
                if (std::max(std::abs(dx), std::abs(dz)) != r) continue; // ring at distance r only
                int cx = camCX + dx, cz = camCZ + dz;
                if (chunks_.count(key(cx, cz))) continue;                // already loaded/requested
                requestChunkLoad(cx, cz, desiredLodForDistance(r), gen); // build at its distance LOD
                ++created;
            }
        }
    }
    return created;
}
