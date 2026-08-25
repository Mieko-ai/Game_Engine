#pragma once
#include <array>
#include <cstdint>
#include <map>
#include <vector>
#include <string>
#include <mutex>
#include <atomic>
#include "../resources/TexturLibary/TextureManager.h"

struct BlockDef {
    int textureManagerID  = -1;  // managerTextureID for bindTextureArray()
    int textureID[6]      = {};  // base layer per face (used as vTexId in shader)
    float color[3]        = {0.6f, 0.6f, 0.6f}; // flat LOD color (RGB 0..1), from .json "color"
    float alpha           = 1.0f; // Deckkraft (TRANSPARENT-Layer), aus .json "alpha"
    // Render-Layer (Minecraft-Stil): 0=SOLID, 1=CUTOUT, 2=TRANSPARENT, weitere
    // aus game.json. Bestimmt Mesh-Strom (Pass) + Palette-Bank + Ausblend-Distanz.
    uint8_t renderLayer   = 0;   // aus .json "renderLayer" (Name)
};

class BlockLib {
public:
    static constexpr int MAX_BLOCK_TYPES = 4096;

    
    BlockLib() {
        blocks_.reserve(MAX_BLOCK_TYPES);
        blocks_.push_back(BlockDef{}); // ID 0 = air sentinel
        blockCount_.store(1, std::memory_order_release);
    }

    // Loader-Thread: gibt stabile ID zurück, lädt .json-Datei + Textur falls nötig.
    // File-I/O passiert außerhalb des Mutex.
    int getBlock(const std::string& blockTag);

    // Render-Thread: Anzahl gültiger Block-Typen (acquire-Semantik).
    int blockCount() const { return blockCount_.load(std::memory_order_acquire); }

    // Render-Thread: direkter Zugriff auf BlockDef (kein Lock, kein Copy).
    // Nur für id < blockCount() aufrufen.
    const BlockDef& getBlockDef(int id) const { return blocks_[id]; }

    // ── Render-Layer-Konfiguration (aus game.json) ──────────────────────────
    // VOR dem ersten Chunk-Request setzen (setUpWorld) — Worker lesen danach nur.
    void setLayerConfig(const std::vector<std::string>& names,
                        const std::array<int8_t, 16>& cullFromLod) {
        layerCount_ = static_cast<int>(std::min<size_t>(names.size(), layerNames_.size()));
        for (int i = 0; i < layerCount_; ++i) layerNames_[i] = names[static_cast<size_t>(i)];
        layerCullFromLod_ = cullFromLod;
    }
    int layerIndexFor(const std::string& name) const {
        for (int i = 0; i < layerCount_; ++i)
            if (layerNames_[i] == name) return i;
        return -1;
    }
    // Ab diesem LOD wird der Layer nicht mehr gemesht (-1 = nie ausblenden).
    int8_t layerCullFromLod(int layer) const {
        return (layer >= 0 && layer < 16) ? layerCullFromLod_[static_cast<size_t>(layer)] : int8_t{-1};
    }
    // Mesher-Fastpath: ist bei diesem LOD überhaupt ein Layer ausgeblendet?
    bool anyLayerCulledAt(int lod) const {
        for (int i = 0; i < layerCount_; ++i) {
            const int8_t c = layerCullFromLod_[static_cast<size_t>(i)];
            if (c >= 0 && lod >= c) return true;
        }
        return false;
    }
    // Ist der Render-Layer dieses Blocks bei diesem LOD unsichtbar?
    bool blockCulledAt(int id, int lod) const {
        if (id <= 0 || id >= blockCount()) return false;
        const int8_t c = layerCullFromLod(blocks_[static_cast<size_t>(id)].renderLayer);
        return c >= 0 && lod >= c;
    }

private:
    std::mutex                 writeMutex_;
    std::map<std::string, int> blocksID_;
    std::vector<BlockDef>      blocks_;       // pre-allokiert, nur append
    std::atomic<int>           blockCount_{0};

    std::array<std::string, 16> layerNames_{};
    std::array<int8_t, 16>      layerCullFromLod_{
        -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1};
    int layerCount_ = 0;
};
