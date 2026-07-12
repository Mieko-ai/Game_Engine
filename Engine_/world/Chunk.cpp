//
// Created by Konstantin on 03.09.2025.
//
#include "Chunk.h"
#include <cassert>

Chunk::Chunk(int cx, int cz)
    : chunkX(cx), chunkZ(cz) {
    blocks.resize(CHUNK_SIZE * CHUNK_SIZE * CHUNK_HEIGHT, 0); // 0 = Air
}

int Chunk::getBlock(int x, int y, int z) const {
    return blocks[index(x, y, z)];
}

void Chunk::setBlock(int x, int y, int z, int blockId) {
    blocks[index(x, y, z)] = static_cast<BlockId>(blockId);
}

int Chunk::index(int x, int y, int z) const {
    return y * CHUNK_SIZE * CHUNK_SIZE + z * CHUNK_SIZE + x;
}

void Chunk::buildMesh() {
    // Später: Generiere das Mesh (Greedy Meshing, Face Culling, VBO Upload)
}

void Chunk::loadFromTags(const std::vector<std::string>& blockTags, BlockLib& blockLib) {
    assert(blockTags.size() == blocks.size());
    for (std::size_t i = 0; i < blockTags.size(); ++i) {
        if (!blockTags[i].empty() && blockTags[i] != "air")
            blocks[i] = static_cast<BlockId>(blockLib.getBlock(blockTags[i]));
    }
}
