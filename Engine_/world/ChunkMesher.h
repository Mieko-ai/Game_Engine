#pragma once
#include <vector>
#include "ChunkMeshData.h"
#include "BlockLib.h"
#include "Chunk.h" // CHUNK_SIZE/CHUNK_HEIGHT + BlockId
#include "TerrainSource.h"

class ChunkMesher {
public:
    // Experimenteller Fernpfad: LOD-7-Zellen werden als Höhenfeld trianguliert;
    // adaptive Mittelpunkte kommen nur an Gipfeln und steilen Zellen hinzu.
    // false stellt die bisherigen flachen Maximalzellen wieder her.
    static constexpr bool kUseAdaptiveFarTriangles = true;

    // Build a chunk mesh from a block snapshot. Used for close-range voxels and
    // as a fallback when a world has no continuous terrain sampler.
    // lod 0   → full greedy mesh
    // lod 1-4 → greedy, skip buried interior slices (LOD 4 carries LOD-5 morph targets)
    // lod 5-6 → block-merged fallback (terrain worlds route these through buildFar)
    // lod 7-8 → silhouette (6 quads)
    // lod 9   → point cloud (one point per surface block)
    static ChunkMeshData build(const std::vector<BlockId>& blocks,
                               const BlockLib& lib,
                               int lod,
                               const NeighborMasks& nb,
                               const std::vector<Block_Data>* blockData = nullptr);

    // Höchstes LOD, in dem Sub-Block-Formen (blockVolume) noch gemesht werden;
    // darüber zählt ein Teilblock als Vollblock. VOR dem ersten Chunk-Request
    // setzen (setUpWorld) — die Worker lesen den Wert danach nur noch.
    // Warum überhaupt begrenzen: buildVolume arbeitet auf einem 2×2×2-Untergitter,
    // also dem 8-fachen Sample-Volumen von buildGreedy, UND ein Halbblock legt die
    // Flächen über/unter sich frei, die sonst weggecullt würden — das kostet
    // Meshing-Zeit und Mesh-Größe (GPU-Upload/Buffer-Growth). Ab ein paar Chunks
    // Entfernung ist ein halber Block kleiner als ein Pixel.
    static void setVolumeMaxLod(int lod) { volumeMaxLod_ = lod; }
    static int  volumeMaxLod() { return volumeMaxLod_; }

    // Terrain mesh directly from the continuous column/density source. Ground
    // uses globally aligned, filtered height samples and adaptive triangles;
    // floating spans and edits remain span geometry. Resident LOD-4..6 chunks
    // and far tiles share this path. Worker-thread-safe.
    static ChunkMeshData buildFar(int chunkX, int chunkZ, int lod,
                                  const TerrainColumnFn& col, const BlockLib& lib,
                                  const ColumnEditIndex* edits = nullptr,
                                  const NeighborMasks* transitionNeighbors = nullptr,
                                  uint8_t transitionMask = 0);

    // Fern-Region (Phase 3): EIN Mesh pro 8×8-Chunk-Region mit 16-Block-Basisraster.
    // Der experimentelle LOD-7-Pfad trianguliert die gemeinsame Höhenquelle und
    // ergänzt Mittelpunkte nur bei Gipfeln/steilen Zellen. Vertices tragen x/z in
    // 4-Block-Einheiten — der Fern-Region-Shader skaliert mit uCoordScaleXZ=8 — y bleibt
    // in Blöcken. Worker-thread-safe.
    static ChunkMeshData buildFarRegion(int regionX, int regionZ,
                                        const TerrainColumnFn& col, const BlockLib& lib,
                                        const ColumnEditIndex* edits = nullptr);

    // Fernband aus der vereinheitlichten Dichte-Quelle (Density-Pyramide):
    // dünne Adapter — Zellsemantik identisch zu den ColumnFn-Varianten, die
    // Spalten kommen aus densityColumn(fn, wx, wz, N); optional kann sourceStep
    // für residente Chunks auf das Kollisions-Lattice angehoben werden. fn sieht
    // diesen Schritt und kann damit band-limiten (siehe TerrainSource.h).
    // Worker-thread-safe.
    // edits (optional): Spieler-Edits des abgedeckten Bereichs, indiziert nach
    // Weltspalte. Werden über die dichte-abgeleiteten Spans gelegt, damit gebaute
    // Strukturen auch in der Ferne sichtbar sind. nullptr = reine Prozedural-Welt.
    static ChunkMeshData buildFar(int chunkX, int chunkZ, int lod,
                                  const TerrainDensityFn& fn, const BlockLib& lib,
                                  const ColumnEditIndex* edits = nullptr,
                                  int sourceStep = 0,
                                  const NeighborMasks* transitionNeighbors = nullptr,
                                  uint8_t transitionMask = 0);
    static ChunkMeshData buildFarRegion(int regionX, int regionZ,
                                        const TerrainDensityFn& fn, const BlockLib& lib,
                                        const ColumnEditIndex* edits = nullptr);

private:
    // Gemeinsamer Fern-Mesher für BEIDE Pfade (Chunk-Tile und Region-Tile). Früher
    // waren das zwei handgepflegte Kopien, deren Bit-Identität die Übernahme-
    // Überlappung garantieren musste — jetzt ist sie strukturell: derselbe Code,
    // nur andere Parameter.
    //   cellUnits: Vertex-x/z in Zell-Einheiten (Region-Shader skaliert) statt Blöcken
    //   quantize : Höhen auf FAR_Y_QUANT runden (lod-7-Semantik)
    // Arbeitet auf SPANS: pro Zelle mehrere solide Intervalle statt einer Höhe →
    // schwebende Strukturen bekommen Deck- UND Bodenfläche statt einer Säule.
    //   edits    : editierte Spalten werden ZUSÄTZLICH zum 4×4-Subsample abgetastet
    //              (sonst fielen dünn besetzte Bauten durchs Sampling-Raster)
    static ChunkMeshData buildFarSpans(int baseX, int baseZ, int N, int C, int lod,
                                       bool cellUnits, bool quantize,
                                       const TerrainColumnSpansFn& col, const BlockLib& lib,
                                       const ColumnEditIndex* edits,
                                       const TerrainColumnSpansFn* morphParent = nullptr,
                                       const TerrainColumnSpansFn* editBase = nullptr,
                                       const NeighborMasks* transitionNeighbors = nullptr,
                                       uint8_t transitionMask = 0);

    // wantEdges: zusaetzlich die Kantenmaske fuers Rand-Overlay erzeugen
    // (ChunkMeshData::edgeMask). Keyt den Greedy-Merge mit, bricht also Quads am
    // 1 Block breiten Rand jeder Materialflaeche auf - deshalb nur einschalten,
    // wenn die Welt ueberhaupt Overlays benutzt und das LOD texturiert wird.
    static ChunkMeshData buildGreedy(const std::vector<BlockId>& blocks,
                                     const BlockLib& lib,
                                     bool skipBuriedSlices,
                                     const NeighborMasks& nb,
                                     int horizontalMorphGrid = 0,
                                     bool wantEdges = false);

    // Greedy mesher on a 2×2×2 subvoxel grid. It is selected only when at least
    // one non-air block has a volume mask other than 0xFF.
    static ChunkMeshData buildVolume(const std::vector<BlockId>& blocks,
                                     const std::vector<Block_Data>* blockData,
                                     const BlockLib& lib,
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

    static inline int volumeMaxLod_ = 1;
};
