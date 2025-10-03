#ifndef CHUNK_H
#define CHUNK_H

#include <vector>

static const int CHUNK_SIZE = 16;
static const int CHUNK_HEIGHT = 256;

class Chunk {
public:
    Chunk(int cx, int cz);

    int getBlock(int x, int y, int z) const;
    void setBlock(int x, int y, int z, int blockId);

    void buildMesh(); // Später: Mesh-Generierung (Greedy Meshing)

    int getChunkX() const { return chunkX; }
    int getChunkZ() const { return chunkZ; }

private:
    int index(int x, int y, int z) const;

    int chunkX;
    int chunkZ;
    std::vector<int> blocks; // Block-IDs (z.B. 0 = Air, 1 = Stein, etc.)
};

#endif // CHUNK_H
