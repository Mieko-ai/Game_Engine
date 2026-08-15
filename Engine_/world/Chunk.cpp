//
// Created by Konstantin on 03.09.2025.
//
#include "Chunk.h"
#include <cassert>

Chunk::Chunk(int cx, int cz)
    : chunkX(cx), chunkZ(cz) {
    blocks.resize(CHUNK_SIZE * CHUNK_SIZE * CHUNK_HEIGHT, 0); // 0 = Air
}

BlockId Chunk::getBlock(int x, int y, int z) const {
    return blocks[index(x, y, z)];
}

void Chunk::setBlock(int x, int y, int z, int blockId) {
    blocks[index(x, y, z)] = static_cast<BlockId>(blockId);
    planesValid_ = false; // Randfläche kann sich geändert haben → lazy neu aufbauen
}

int Chunk::index(int x, int y, int z) const {
    return y * CHUNK_SIZE * CHUNK_SIZE + z * CHUNK_SIZE + x;
}

void Chunk::rebuildBoundaryPlanes() {
    const int CS = CHUNK_SIZE, CH = CHUNK_HEIGHT;
    planeXmin_.resize(static_cast<std::size_t>(CH) * CS);
    planeXmax_.resize(static_cast<std::size_t>(CH) * CS);
    planeZmin_.resize(static_cast<std::size_t>(CH) * CS);
    planeZmax_.resize(static_cast<std::size_t>(CH) * CS);
    for (int y = 0; y < CH; ++y) {
        for (int z = 0; z < CS; ++z) {
            planeXmin_[y * CS + z] = blocks[index(0,      y, z)] != 0;
            planeXmax_[y * CS + z] = blocks[index(CS - 1, y, z)] != 0;
        }
        for (int x = 0; x < CS; ++x) {
            planeZmin_[y * CS + x] = blocks[index(x, y, 0)]      != 0;
            planeZmax_[y * CS + x] = blocks[index(x, y, CS - 1)] != 0;
        }
    }
    planesValid_ = true;
}

const std::vector<uint8_t>& Chunk::boundaryPlane(BoundaryFace f) {
    if (!planesValid_) rebuildBoundaryPlanes();
    switch (f) {
        case BoundaryFace::Xmin: return planeXmin_;
        case BoundaryFace::Xmax: return planeXmax_;
        case BoundaryFace::Zmin: return planeZmin_;
        default:                 return planeZmax_;
    }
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
    planesValid_ = false; // Blöcke neu befüllt → Randflächen neu aufbauen
}
