#pragma once
#include <algorithm>
#include <cstdlib>
#include <limits>
#include <vector>
#include <atomic>
#include <thread>
#include <mutex>

#include "core/ThreadSafeQueue.h"
#include "loading/LoadTypes.h"
#include "loading/EntityLoader.h"
#include "loading/ResourceData.h"
#include "loading/AssetLoader.h"
#include "world/ChunkMesher.h"
#include "world/BlockLib.h"
#include "world/TerrainSource.h"

using namespace ecs;

class Loaderloop {
public:
    static void init(std::size_t maxRequestsInFlight = 128) {
        maxRequestsInFlight_ = maxRequestsInFlight;
        pendingRequestCount_.store(0);
        cancel_.store(false, std::memory_order_release);
        // Mesh on a pool of worker threads (ChunkMesher::build is pure → parallel-safe),
        // leaving one core for the update/render threads. More workers = faster fill of
        // a large streaming radius.
        unsigned hw = std::thread::hardware_concurrency();
        unsigned n  = hw > 2 ? hw - 1 : 1;
        n = std::min(n, 6u); // Verhindert zu viele gleichzeitige Mesh-Allokationen.
        workers_.clear();
        for (unsigned i = 0; i < n; ++i)
            workers_.emplace_back([] { worker_loop(); });
    }

    static void shutdown() {
        cancel_.store(true, std::memory_order_release);
        highPriorityQueue_.notify_all();
        requestQueue_.notify_all();
        readyCpuQueue_.notify_all();
        for (auto& w : workers_)
            if (w.joinable()) w.join();
        workers_.clear();
    }

    static bool enqueue_request(const LoadRequest& newRequest) {
        if (!can_accept_request()) return false;
        pendingRequestCount_.fetch_add(1, std::memory_order_relaxed);
        if (newRequest.chunkRequest.has_value() && newRequest.chunkRequest->highPriority)
            highPriorityQueue_.push(newRequest);
        else
            requestQueue_.push(newRequest);
        return true;
    }

    static bool can_accept_request() {
        return pendingRequestCount_.load(std::memory_order_relaxed) < maxRequestsInFlight_;
    }

    // Gate für Niedrig-Priorität (Fernband): nur annehmen, solange die halbe
    // Kapazität frei bleibt — Nahband-Loads können so nie ausgehungert werden.
    static bool hasLowPrioCapacity() {
        return pendingRequestCount_.load(std::memory_order_relaxed) < maxRequestsInFlight_ / 2;
    }

    // Aktuelles Streaming-Zentrum für die dynamische Auswahl wartender Nahband-
    // Jobs. Bei Richtungswechseln arbeiten Worker dadurch zuerst an Chunks, die
    // jetzt nahe der Kamera liegen, statt eine alte FIFO-Warteschlange abzuarbeiten.
    static void setChunkPriorityCenter(int chunkX, int chunkZ) {
        chunkPriorityCenterX_.store(chunkX, std::memory_order_relaxed);
        chunkPriorityCenterZ_.store(chunkZ, std::memory_order_relaxed);
    }

    static void take_ready_cpu(std::vector<LoadResult>& out) {
        readyCpuQueue_.drain_into(out);
    }

    static void waitUntilDone() {
        while (pendingRequestCount_.load(std::memory_order_acquire) > 0)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    static void stop() {
        cancel_.store(true, std::memory_order_release);
    }

    // Provide block library for chunk meshing
    static void setBlockLib(BlockLib* lib) { blockLib_ = lib; }
    // Lesender Zugriff fuer den Update-Thread (ChunkManager::gatherNeighborMasks
    // fragt darueber ab, ob die Welt ueberhaupt Rand-Overlays benutzt).
    static const BlockLib* blockLib() { return blockLib_; }

    // Spalten-Sampler fürs Fernband (zeigt auf das stabile WorldBase::heightGen_-
    // Member; vor dem Start des Update-Loops setzen). nullptr/leer = kein Fernband.
    static void setColumnSampler(const TerrainColumnFn* fn) { columnFn_ = fn; }

    // Dichte-Sampler (Density-Pyramide; zeigt auf das stabile WorldBase::densityFn_-
    // Member). Ist er gesetzt UND nicht leer, gewinnt er im Fernband-Dispatch vor
    // dem Spalten-Sampler — Übergangsmechanik, bis der Spalten-Pfad entfällt.
    static void setDensitySampler(const TerrainDensityFn* fn) { densityFn_ = fn; }

    // Optionaler Sampler für halbe Blöcke an der Terrainoberfläche.
    static void setBlockVolumeSampler(const TerrainBlockVolumeFn* fn) { blockVolumeFn_ = fn; }

private:
    static void worker_loop() {
        while (!cancel_.load(std::memory_order_acquire)) {
            LoadRequest req{};
            // Beide Queues pollen, High-Prio zuerst. BEWUSST kein blockierendes
            // wait_and_pop mehr: dessen Condition-Variable gehört der Normal-
            // Queue, High-Prio-Pushes wecken sie nicht. Kommen nur noch High-
            // Prio-Requests (Preload-Endphase: checkDirtyChunks-Nachzügler,
            // keine neuen Stream-Requests), verhungerten die Worker sonst und
            // waitUntilDone() hing endlos (weißer Screen beim Start). 1 ms
            // Idle-Schlaf ist für Bulk-Meshing-Latenz irrelevant.
            const int priorityCenterX = chunkPriorityCenterX_.load(std::memory_order_relaxed);
            const int priorityCenterZ = chunkPriorityCenterZ_.load(std::memory_order_relaxed);
            auto distanceToPriorityCenter = [priorityCenterX, priorityCenterZ](const LoadRequest& item) {
                if (!item.chunkRequest.has_value()) return std::numeric_limits<long long>::max();
                const ChunkLoadRequest& chunk = *item.chunkRequest;
                const long long dx = std::llabs(static_cast<long long>(chunk.chunkX) - priorityCenterX);
                const long long dz = std::llabs(static_cast<long long>(chunk.chunkZ) - priorityCenterZ);
                return std::max(dx, dz);
            };
            if (!highPriorityQueue_.try_pop_best(req, [&](const LoadRequest& a, const LoadRequest& b) {
                    return distanceToPriorityCenter(a) < distanceToPriorityCenter(b);
                })) {
                if (!requestQueue_.try_pop(req)) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
                    continue;
                }
            }

            if (req.chunkRequest.has_value()) {
                // Chunk mesh generation
                const ChunkLoadRequest& cr = *req.chunkRequest;
                BlockLib fallback;
                BlockLib& lib = blockLib_ ? *blockLib_ : fallback;
                const bool density = densityFn_ && *densityFn_;
                const bool column  = columnFn_  && *columnFn_;
                // LOD 3 bleibt texturiert, teilt sich aber die Höhenfeld-Geometrie
                // von LOD 4. So treffen beide Darstellungen an Chunk-Kanten exakt
                // dieselbe Oberfläche, statt Voxel- und Dichte-Samples zu mischen.
                const int terrainLod = cr.lodLevel == 3 ? 4 : cr.lodLevel;

                ChunkMeshData meshData;
                std::vector<BlockId> genBlocks;
                std::vector<Block_Data> genBlockData;
                // Fern-Builds: Bereichs-Edits nach Weltspalte indizieren, damit der
                // Mesher gebaute Strukturen über die Dichte-Spans legen kann.
                ColumnEditIndex editIndex;
                for (const AreaEdit& e : cr.areaEdits)
                    editIndex[columnKey(e.wx, e.wz)].emplace_back(static_cast<int>(e.y), e.block);
                for (const BlockEdit& e : cr.edits) {
                    if (e.localIdx >= CHUNK_SIZE * CHUNK_SIZE * CHUNK_HEIGHT) continue;
                    const int y = e.localIdx / (CHUNK_SIZE * CHUNK_SIZE);
                    const int rem = e.localIdx % (CHUNK_SIZE * CHUNK_SIZE);
                    const int lz = rem / CHUNK_SIZE;
                    const int lx = rem % CHUNK_SIZE;
                    editIndex[columnKey(cr.chunkX * CHUNK_SIZE + lx,
                                        cr.chunkZ * CHUNK_SIZE + lz)]
                        .emplace_back(y, e.block);
                }
                const ColumnEditIndex* editIdxPtr = editIndex.empty() ? nullptr : &editIndex;
                if (cr.generate && density) {
                    // Worker-Generierung (Density-Pyramide): Blöcke HIER füllen
                    // statt auf dem Update-Thread; der Commit übernimmt genBlocks
                    // in den Chunk und markiert dann die Nachbarn dirty.
                    genBlocks.assign(
                        static_cast<size_t>(CHUNK_SIZE) * CHUNK_SIZE * CHUNK_HEIGHT, 0);
                    densityFillBlocks(genBlocks, cr.chunkX, cr.chunkZ, *densityFn_,
                                      cr.genLattice);
                    if (blockVolumeFn_ && *blockVolumeFn_)
                        applyDensityBlockVolumes(genBlocks, genBlockData,
                                                 cr.chunkX, cr.chunkZ, *blockVolumeFn_);
                    // Spieler-Edits über das prozedurale Terrain legen (autoritativ),
                    // BEVOR gemesht wird — sonst zeigte der Chunk kurz die Rohwelt.
                    EditStore::apply(genBlocks, genBlockData, cr.edits);
                    if (cr.lodLevel >= 3) {
                        // Keep voxel blocks for collision, but render their distant
                        // surface from the shared adaptive terrain representation.
                        // LOD 3 uses the LOD-4 geometry while retaining its own
                        // textured render style below.
                        meshData = ChunkMesher::buildFar(cr.chunkX, cr.chunkZ, terrainLod,
                                                         *densityFn_, lib, editIdxPtr,
                                                         cr.genLattice, &cr.neighbors,
                                                         cr.terrainTransitionMask);
                    } else {
                        meshData = ChunkMesher::build(genBlocks, lib, cr.lodLevel, cr.neighbors,
                                                      &genBlockData);
                    }
                } else if (cr.regionTile && density) {
                    // Fern-Region (Phase 3): ein Mesh für die ganze 8×8-Region;
                    // chunkX/chunkZ sind der Region-Eck-Chunk → >>3 ergibt die Region.
                    meshData = ChunkMesher::buildFarRegion(cr.chunkX >> 3, cr.chunkZ >> 3,
                                                           *densityFn_, lib, editIdxPtr);
                } else if (cr.regionTile && column) {
                    meshData = ChunkMesher::buildFarRegion(cr.chunkX >> 3, cr.chunkZ >> 3,
                                                           *columnFn_, lib, editIdxPtr);
                } else if (cr.farTile && density) {
                    // Fernband: aus der Terrain-Quelle meshen (kein blocks-Snapshot);
                    // Dichte-Sampler gewinnt vor Spalten-Sampler (Migrations-Übergang).
                    meshData = ChunkMesher::buildFar(cr.chunkX, cr.chunkZ, cr.lodLevel,
                                                     *densityFn_, lib, editIdxPtr,
                                                     cr.genLattice);
                } else if (!cr.regionTile && density && cr.lodLevel >= 3) {
                // LOD rebuild of a resident chunk: use the same continuous
                    // density surface as its far-tile successor. The generated
                    // voxel snapshot remains authoritative for collision only.
                    meshData = ChunkMesher::buildFar(cr.chunkX, cr.chunkZ, terrainLod,
                                                     *densityFn_, lib, editIdxPtr,
                                                     cr.genLattice, &cr.neighbors,
                                                     cr.terrainTransitionMask);
                } else if (cr.farTile && column) {
                    meshData = ChunkMesher::buildFar(cr.chunkX, cr.chunkZ, cr.lodLevel,
                                                     *columnFn_, lib, editIdxPtr);
                } else if (!cr.regionTile && column && cr.lodLevel >= 3) {
                    meshData = ChunkMesher::buildFar(cr.chunkX, cr.chunkZ, terrainLod,
                                                     *columnFn_, lib, editIdxPtr,
                                                     &cr.neighbors, cr.terrainTransitionMask);
                } else {
                    // Nahband aus Snapshot (Re-Mesh/Edit) — bzw. leeres Mesh, wenn
                    // ein generate-/Fern-Request ohne Sampler ankommt.
                    meshData = ChunkMesher::build(cr.blocksCopy, lib, cr.lodLevel,
                                                  cr.neighbors, &cr.blockDataCopy);
                }

                if ((density || column) && cr.lodLevel == 3) {
                    // The geometry was built with LOD-4 sampling, but it must
                    // remain in the textured LOD-3 draw path. Keep its LOD-5
                    // targets so a late LOD-3 mesh stays stitched to a neighbor
                    // that has already started morphing toward LOD 5.
                    meshData.lodLevel = 3;
                }

                LoadResult result;
                result.chunkResult = ChunkMeshResult{
                    cr.chunkX, cr.chunkZ, cr.lodLevel, std::move(meshData), true, cr.farTile,
                    cr.regionTile, std::move(genBlocks), std::move(genBlockData)
                };
                readyCpuQueue_.push(std::move(result));

            } else {
                // Entity loading touches shared resource caches and was single-threaded
                // before the worker pool — serialise it so only chunk meshing runs in
                // parallel (the actual throughput hot path).
                std::lock_guard<std::mutex> entityGuard(entityMutex_);
                EntityLoader entity_loader;

                if (req.szene_File != "empty") {
                    AssetLoader loader;
                    SceneResources scene = loader.loadScene(req.szene_File);

                    for (const auto& entityDesc : scene.entities) {
                        LoadRequest entityReq;
                        entityReq.style_tag = entityDesc.optionFile;
                        entityReq.pos       = entityDesc.position;
                        entityReq.entityId  = -1;

                        LoadResult result = entity_loader.prepareComponents(entityReq);
                        readyCpuQueue_.push(std::move(result));
                    }
                } else if (req.style_tag != "empty") {
                    LoadResult result = entity_loader.prepareComponents(req);
                    readyCpuQueue_.push(std::move(result));
                }
            }

            pendingRequestCount_.fetch_sub(1, std::memory_order_relaxed);
        }
    }

    static inline std::mutex entityMutex_; // serialises the entity-loading branch
    static inline std::atomic_bool cancel_ = false;
    static inline std::size_t maxRequestsInFlight_ = 512;
    static inline std::atomic<std::size_t> pendingRequestCount_ = 0;
    static inline std::atomic<int> chunkPriorityCenterX_ = 0;
    static inline std::atomic<int> chunkPriorityCenterZ_ = 0;
    static inline std::vector<std::thread> workers_;
    static inline ThreadSafeQueue<LoadRequest> highPriorityQueue_;
    static inline ThreadSafeQueue<LoadRequest> requestQueue_;
    static inline ThreadSafeQueue<LoadResult>  readyCpuQueue_;
    static inline BlockLib* blockLib_ = nullptr;
    static inline const TerrainColumnFn* columnFn_ = nullptr;
    static inline const TerrainDensityFn* densityFn_ = nullptr;
    static inline const TerrainBlockVolumeFn* blockVolumeFn_ = nullptr;
};
