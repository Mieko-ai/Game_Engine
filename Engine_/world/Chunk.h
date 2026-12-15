#ifndef CHUNK_H
#define CHUNK_H

#include <vector>
#include <unordered_map>
#include <string>
#include <atomic>
#include <cstdint>
#include "BlockLib.h"
#include "Block_Data.h"

static const int CHUNK_SIZE = 16;
// Vertical extent of a chunk column. Kept well within the packed-vertex 9-bit Y
// range (0..511). Lowered from 511 so the unused upper slices stop costing block
// memory; a chunk is therefore 16 × 16 × 255 = 65280 blocks = 63.75 KiB.
static const int CHUNK_HEIGHT = 255;

// Block IDs fit in a byte (0 = air). Storing the chunk volume as uint8_t instead of
// int cuts block memory 4× — critical for large render distances / many chunks.

class Chunk {
public:
    Chunk(int cx, int cz);

    BlockId getBlock(int x, int y, int z) const;
    uint8_t getBlockVolume(int x, int y, int z) const;

    void setBlock(int x, int y, int z, int blockId);
    void setBlockVolume(int x, int y, int z, uint8_t blockVolume);

    bool hasBlockData(int x, int y, int z) const;

    Block_Data &getBlockData(int x, int y, int z);

    bool hasInventory(int x, int y, int z) const;
    std::vector<int>& getInventory(int x, int y, int z);
    void removeInventory(int x, int y, int z);

    void buildMesh(); // Später: Mesh-Generierung (Greedy Meshing)

    // Loaderloop-Worker-Thread: befüllt blocks[] aus String-Tags via BlockLib.
    // blockTags muss gleiche Größe wie blocks haben (CHUNK_SIZE²×CHUNK_HEIGHT).
    void loadFromTags(const std::vector<std::string> &blockTags, BlockLib &blockLib);

    int getChunkX() const { return chunkX; }
    int getChunkZ() const { return chunkZ; }

    void markDirty() { meshDirty_.store(true, std::memory_order_release); }
    void clearDirty() { meshDirty_.store(false, std::memory_order_release); }
    bool isDirty() const { return meshDirty_.load(std::memory_order_acquire); }

    // ── Randflächen-Volume für Cross-Chunk-Face-Culling ─────────────────────
    // Die 4 horizontalen Randflächen (8-bit blockVolume), lazy aus dem Chunk berechnet:
    // beim ersten Zugriff nach einer Blockänderung neu aufgebaut, danach gecacht.
    // gatherNeighborMasks kopiert diese statt pro Request ~8K Nachbarblöcke neu zu
    // scannen. Werte sind bit-identisch zum alten getBlock-Scan. NUR Update-Thread
    // (blocks ändert sich nur dort; alle Consumer sind Update-Thread-seitig).
    // Indexierung wie NeighborMasks: X-Flächen [y*CHUNK_SIZE+z], Z-Flächen [y*CHUNK_SIZE+x].
    enum class BoundaryFace { Xmin = 0, Xmax, Zmin, Zmax };

    const std::vector<uint8_t> &boundaryPlane(BoundaryFace f);

    void invalidateBoundaryPlanes() { planesValid_ = false; }

    // Accessed only from render thread after GPU upload
    unsigned gpuVao = 0;
    unsigned gpuVbo = 0;
    unsigned gpuEbo = 0;
    int gpuIndexCount = 0;
    int uploadedLod = -1;

private:
    int index(int x, int y, int z) const;

    void rebuildBoundaryPlanes();

    // Legt blockData bei Bedarf an (s. dort). Nur vor SCHREIBendem Zugriff nötig.
    void ensureBlockData();
    // Lesender Zugriff, der die leere Repräsentation versteht.
    uint8_t volumeAt(int blockIndex) const;

    int chunkX;
    int chunkZ;
    std::vector<BlockId> blocks; // Block-IDs (z.B. 0 = Air, 1 = Stein, etc.)
    // Zustand je Blockposition. LEER heißt "überall Default" — erst der erste
    // schreibende Zugriff legt das Array an. Sonst trüge JEDER Chunk 191,25 KiB
    // (65280 × 3 B, das Dreifache des Block-Arrays selbst) mit sich herum, in
    // aller Regel komplett gefüllt mit Default-Werten. Der Mesher behandelt eine
    // leere/kurze blockData ohnehin als Default (s. volumeAt in ChunkMesher.cpp),
    // die Semantik bleibt identisch.
    // ACHTUNG: In GreenFlora greift die Lazy-Regel kaum. Sobald die Welt ein
    // blockVolumeFn setzt, materialisiert applyDensityBlockVolumes das Array für
    // jeden Chunk, dessen Oberfläche einen Teilblock liefert — bei einer 255er-
    // Säule also für fast jeden. Bei den gemessenen ~4600 residenten Chunks sind
    // das bis zu ~860 MiB, und abweichen tun davon nur die wenigen hundert
    // Oberflächen-Voxel. Spärliche Darstellung wäre der Ausweg.
    std::vector<Block_Data> blockData;
    std::unordered_map<int, std::vector<int>> inventories; // Nur Container-Blöcke
    std::atomic<bool> meshDirty_{true};

    // Gecachte Randflächen (s. boundaryPlane). planesValid_ = false ⇒ nächster
    // boundaryPlane-Aufruf baut neu. Invalidiert an jeder blocks-Mutation:
    // setBlock/loadFromTags (hier) + blocks=-Move im Commit (ChunkManager, friend).
    std::vector<uint8_t> planeXmin_, planeXmax_, planeZmin_, planeZmax_;
    bool planesValid_ = false;

    friend class ChunkManager;
};

#endif // CHUNK_H
