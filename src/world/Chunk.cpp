//
// Created by Konstantin on 03.09.2025.
//
#include "world/Chunk.h"

Chunk::Chunk(int cx, int cz)
    : chunkX(cx), chunkZ(cz) {
    blocks.resize(CHUNK_SIZE * CHUNK_SIZE * CHUNK_HEIGHT, 0); // 0 = Air
}

int Chunk::getBlock(int x, int y, int z) const {
    return blocks[index(x, y, z)];
}

void Chunk::setBlock(int x, int y, int z, int blockId) {
    blocks[index(x, y, z)] = blockId;
}

int Chunk::index(int x, int y, int z) const {
    return y * CHUNK_SIZE * CHUNK_SIZE + z * CHUNK_SIZE + x;
}

void Chunk::buildMesh() {
    // Später: Generiere das Mesh (Greedy Meshing, Face Culling, VBO Upload)
}
