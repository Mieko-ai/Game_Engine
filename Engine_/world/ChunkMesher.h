#pragma once
#include <vector>
#include "ChunkMeshData.h"
#include "BlockLib.h"
#include "Chunk.h" // CHUNK_SIZE/CHUNK_HEIGHT + BlockId
#include "TerrainSource.h"

class ChunkMesher {
public:
    // Build a chunk mesh from a block snapshot.
    // lod 0   → full greedy mesh
    // lod 1-3 → greedy, skip buried interior slices
    // lod 4-6 → block-merged (NxN cells, N = 2^(lod-3))
    // lod 7-8 → silhouette (6 quads)
    // lod 9   → point cloud (one point per surface block)
    static ChunkMeshData build(const std::vector<BlockId>& blocks,
                               const BlockLib& lib,
                               int lod,
                               const NeighborMasks& nb);

    // Fernband (Phase 2): Mesh direkt aus der Spaltenfunktion — ohne blocks-Array.
    // Zellsemantik spiegelt buildMerged (Zell-Top = ceil(maxH/N)·N, N = 2^(lod-3),
    // bei lod 7 auf 16 = 1 Zelle/Chunk geklemmt), damit die Nahband→Fernband-Grenze
    // nahtlos ist. Nachbarzellen werden über Weltkoordinaten gesampelt (auch über
    // Chunk-Grenzen hinweg) → keine NeighborMasks nötig. Worker-thread-safe.
    static ChunkMeshData buildFar(int chunkX, int chunkZ, int lod,
                                  const TerrainColumnFn& col, const BlockLib& lib);

    // Fern-Region (Phase 3): EIN Mesh pro 8×8-Chunk-Region in lod-7-Zellsemantik
    // (Zelle = 16 Blöcke, Höhen = ceil(maxH/16)·16 wie buildFar bei lod 7 → die
    // Chunk-Tile↔Region-Tile-Grenze bleibt fugenlos). Vertices tragen x/z in
    // ZELL-Einheiten (0..8) — der Region-Shader skaliert mit uCoordScaleXZ=16 —
    // y bleibt in Blöcken. Worker-thread-safe.
    static ChunkMeshData buildFarRegion(int regionX, int regionZ,
                                        const TerrainColumnFn& col, const BlockLib& lib);

    // Fernband aus der vereinheitlichten Dichte-Quelle (Density-Pyramide):
    // dünne Adapter — Zellsemantik identisch zu den ColumnFn-Varianten, die
    // Spalten kommen aus densityColumn(fn, wx, wz, N); fn sieht step = N und
    // kann damit band-limiten (siehe TerrainSource.h). Worker-thread-safe.
    static ChunkMeshData buildFar(int chunkX, int chunkZ, int lod,
                                  const TerrainDensityFn& fn, const BlockLib& lib);
    static ChunkMeshData buildFarRegion(int regionX, int regionZ,
                                        const TerrainDensityFn& fn, const BlockLib& lib);

private:
    static ChunkMeshData buildGreedy(const std::vector<BlockId>& blocks,
                                     const BlockLib& lib,
                                     bool skipBuriedSlices,
                                     const NeighborMasks& nb);

    static ChunkMeshData buildMerged(const std::vector<BlockId>& blocks,
                                     const BlockLib& lib,
                                     int mergeN);

    static ChunkMeshData buildSilhouette(const std::vector<BlockId>& blocks,
                                          const BlockLib& lib);

    static ChunkMeshData buildPoints(const std::vector<BlockId>& blocks,
                                     const BlockLib& lib,
                                     const NeighborMasks& nb);

    // Returns 0 for air, block ID otherwise
    static int blockAt(const std::vector<BlockId>& blocks, int x, int y, int z);

    // Solidity at chunk-local (x,y,z); one step outside on ±X/±Z consults the
    // neighbour masks, Y-extremes and corners are air. Used for face visibility.
    static bool isSolidWorld(const std::vector<BlockId>& blocks, const NeighborMasks& nb,
                             int x, int y, int z);

    static bool isSolid(int blockId) { return blockId != 0; }
};
