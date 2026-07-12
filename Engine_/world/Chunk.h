#ifndef CHUNK_H
#define CHUNK_H

#include <vector>
#include <string>
#include <atomic>
#include <cstdint>
#include "BlockLib.h"

static const int CHUNK_SIZE = 16;
// Vertical extent of a chunk column. Kept well within the packed-vertex 9-bit Y
// range (0..511). Lowered from 511 → 128: terrain only uses the lower slices, so the
// old value wasted ~75% of every chunk's block memory.
static const int CHUNK_HEIGHT = 128;

// Block IDs fit in a byte (0 = air). Storing the chunk volume as uint8_t instead of
// int cuts block memory 4× — critical for large render distances / many chunks.
using BlockId = std::uint8_t;

class Chunk {
public:
    Chunk(int cx, int cz);

    int getBlock(int x, int y, int z) const;
    void setBlock(int x, int y, int z, int blockId);

    void buildMesh(); // Später: Mesh-Generierung (Greedy Meshing)

    // Loaderloop-Worker-Thread: befüllt blocks[] aus String-Tags via BlockLib.
    // blockTags muss gleiche Größe wie blocks haben (CHUNK_SIZE²×CHUNK_HEIGHT).
    void loadFromTags(const std::vector<std::string>& blockTags, BlockLib& blockLib);

    int getChunkX() const { return chunkX; }
    int getChunkZ() const { return chunkZ; }

    void markDirty()  { meshDirty_.store(true,  std::memory_order_release); }
    void clearDirty() { meshDirty_.store(false, std::memory_order_release); }
    bool isDirty()    const { return meshDirty_.load(std::memory_order_acquire); }

    // Accessed only from render thread after GPU upload
    unsigned gpuVao = 0;
    unsigned gpuVbo = 0;
    unsigned gpuEbo = 0;
    int      gpuIndexCount = 0;
    int      uploadedLod   = -1;
    // Update-thread only: Chebyshev distance (in chunks) at which the current mesh
    // LOD was last (re)built. Drives the distance-LOD hysteresis in
    // ChunkManager::updateChunkLods so a chunk only re-meshes after the camera has
    // moved far enough, not every time it sits on a LOD-band boundary.
    int      lodAnchorDist = -1;

private:
    int index(int x, int y, int z) const;

    int chunkX;
    int chunkZ;
    std::vector<BlockId> blocks; // Block-IDs (z.B. 0 = Air, 1 = Stein, etc.)
    std::atomic<bool> meshDirty_{true};

    friend class ChunkManager;
};

#endif // CHUNK_H
