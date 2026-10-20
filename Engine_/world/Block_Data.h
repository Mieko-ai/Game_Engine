//
// Created by Konstantin on 28.08.2026.
//

#ifndef GAME_ENGINE_BLOCK_DATA_H
#define GAME_ENGINE_BLOCK_DATA_H

#include <cstdint>

using BlockId = std::uint8_t;

enum BlockID : uint8_t {
    Air = 0
};


enum binary_block_volume : uint8_t {
    U_LinksVorne = 1 << 0, // 0b00000001 (1)
    U_RechtsVorne = 1 << 1, // 0b00000010 (2)
    U_LinksHinten = 1 << 2, // 0b00000100 (4)
    U_RechtsHinten = 1 << 3, // 0b00001000 (8)

    // Obere Ebene (Vorne & Hinten)
    O_LinksVorne = 1 << 4, // 0b00010000 (16)
    O_RechtsVorne = 1 << 5, // 0b00100000 (32)
    O_LinksHinten = 1 << 6, // 0b01000000 (64)
    O_RechtsHinten = 1 << 7 // 0b10000000 (128)
};

enum class BlockFacing : uint8_t {
    PosX, NegX, PosY, NegY, PosZ, NegZ
};

// Fester, kompakter Zustand pro Blockposition. Große bzw. variable Daten wie
// Inventare liegen separat im Chunk, damit nicht jeder Block einen vector trägt.
struct Block_Data {
    // Integration-test default: every non-air block is a lower half slab.
    // Use 0b11111111 for a full block, or combine binary_block_volume bits for
    // stairs, corners, and other 2×2×2 voxel shapes.
    uint8_t blockVolume = 0xFF;
    BlockFacing facing = BlockFacing::PosX;
    uint8_t flags = 0;

    static constexpr uint8_t HasInventory = 1 << 0;
};


#endif //GAME_ENGINE_BLOCK_DATA_H
