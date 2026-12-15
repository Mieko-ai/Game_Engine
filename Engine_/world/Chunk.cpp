//
// Created by Konstantin on 03.09.2025.
//
#include "Chunk.h"
#include <cassert>

Chunk::Chunk(int cx, int cz)
    : chunkX(cx), chunkZ(cz) {
    blocks.resize(CHUNK_SIZE * CHUNK_SIZE * CHUNK_HEIGHT);
    // blockData bleibt leer = "überall Default" (s. Chunk.h).
}

BlockId Chunk::getBlock(int x, int y, int z) const {
    return blocks[index(x, y, z)];
}

uint8_t Chunk::getBlockVolume(int x, int y, int z) const {
    return volumeAt(index(x, y, z));
}


void Chunk::setBlock(int x, int y, int z, int blockId) {
    const int blockIndex = index(x, y, z);
    const BlockId newBlockId = static_cast<BlockId>(blockId);
    if (blocks[blockIndex] != newBlockId) {
        if (!blockData.empty()) blockData[blockIndex] = {};
        inventories.erase(blockIndex);
    }
    blocks[blockIndex] = newBlockId;
    planesValid_ = false; // Randfläche kann sich geändert haben → lazy neu aufbauen
}

void Chunk::setBlockVolume(int x, int y, int z, uint8_t blockVolume) {
    const int blockIndex = index(x, y, z);
    if (blockData.empty() && blockVolume == Block_Data{}.blockVolume) return;
    ensureBlockData();
    blockData[static_cast<std::size_t>(blockIndex)].blockVolume = blockVolume;
    planesValid_ = false;
}

void Chunk::ensureBlockData() {
    if (blockData.empty()) blockData.assign(blocks.size(), Block_Data{});
}

uint8_t Chunk::volumeAt(int blockIndex) const {
    return blockData.empty() ? Block_Data{}.blockVolume
                             : blockData[static_cast<std::size_t>(blockIndex)].blockVolume;
}

bool Chunk::hasBlockData(int x, int y, int z) const {
    const int blockIndex = index(x, y, z);
    return blockIndex >= 0 &&
           static_cast<std::size_t>(blockIndex) < blocks.size();
}

Block_Data& Chunk::getBlockData(int x, int y, int z) {
    ensureBlockData(); // schreibender Zugriff → Array jetzt materialisieren
    return blockData[index(x, y, z)];
}

bool Chunk::hasInventory(int x, int y, int z) const {
    const int blockIndex = index(x, y, z);
    return inventories.find(blockIndex) != inventories.end();
}

std::vector<int>& Chunk::getInventory(int x, int y, int z) {
    const int blockIndex = index(x, y, z);
    ensureBlockData();
    blockData[blockIndex].flags |= Block_Data::HasInventory;
    return inventories[blockIndex];
}

void Chunk::removeInventory(int x, int y, int z) {
    const int blockIndex = index(x, y, z);
    inventories.erase(blockIndex);
    if (!blockData.empty())
        blockData[blockIndex].flags &= ~Block_Data::HasInventory;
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
            const int minIndex = index(0,      y, z);
            const int maxIndex = index(CS - 1, y, z);
            planeXmin_[y * CS + z] = blocks[minIndex] != Air ? volumeAt(minIndex) : 0;
            planeXmax_[y * CS + z] = blocks[maxIndex] != Air ? volumeAt(maxIndex) : 0;
        }
        for (int x = 0; x < CS; ++x) {
            const int minIndex = index(x, y, 0);
            const int maxIndex = index(x, y, CS - 1);
            planeZmin_[y * CS + x] = blocks[minIndex] != Air ? volumeAt(minIndex) : 0;
            planeZmax_[y * CS + x] = blocks[maxIndex] != Air ? volumeAt(maxIndex) : 0;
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
    blockData.clear(); // = überall Default, s. Chunk.h
    inventories.clear();
    for (std::size_t i = 0; i < blockTags.size(); ++i) {
        if (!blockTags[i].empty() && blockTags[i] != "air")
            blocks[i] = static_cast<BlockId>(blockLib.getBlock(blockTags[i]));
    }
    planesValid_ = false; // Blöcke neu befüllt → Randflächen neu aufbauen
}
