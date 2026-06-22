#ifndef CHUNK_H
#define CHUNK_H

#include <vector>
#include <string>
#include <atomic>
#include "BlockLib.h"

static const int CHUNK_SIZE = 16;
static const int CHUNK_HEIGHT = 256;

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

private:
    int index(int x, int y, int z) const;

    int chunkX;
    int chunkZ;
    std::vector<int> blocks; // Block-IDs (z.B. 0 = Air, 1 = Stein, etc.)
    std::atomic<bool> meshDirty_{true};

    friend class ChunkManager;
};

#endif // CHUNK_H
