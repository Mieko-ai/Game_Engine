#include "EditStore.h"

#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>

namespace {
// Dateiformat: "MEDT" + Version + Regionskoords + je Chunk {cx, cz, count,
// [(idx, block, blockVolume)…]}. Version 1 speichert nur idx und block.
// Version im Header, damit ältere Welten weiterhin gelesen werden können.
constexpr char     kMagic[4]  = {'M', 'E', 'D', 'T'};
constexpr uint32_t kVersion   = 2;

template <typename T>
void writePod(std::vector<uint8_t>& out, const T& v) {
    const auto* p = reinterpret_cast<const uint8_t*>(&v);
    out.insert(out.end(), p, p + sizeof(T));
}

// Liest T an cursor; false bei Bereichsüberschreitung (defekte/abgeschnittene Datei).
template <typename T>
bool readPod(const std::vector<uint8_t>& in, size_t& cursor, T& out) {
    if (cursor + sizeof(T) > in.size()) return false;
    std::memcpy(&out, in.data() + cursor, sizeof(T));
    cursor += sizeof(T);
    return true;
}
} // namespace

EditStore::~EditStore() {
    shutdown();
}

void EditStore::init(std::string saveDir) {
    saveDir_ = std::move(saveDir);
    if (saveDir_.empty()) return; // Persistenz aus → reiner In-Memory-Betrieb
    std::error_code ec;
    std::filesystem::create_directories(saveDir_, ec);
    if (ec) {
        std::cerr << "[EditStore] Save-Verzeichnis '" << saveDir_
                  << "' nicht anlegbar (" << ec.message() << ") — Persistenz aus." << std::endl;
        saveDir_.clear();
        return;
    }
    saveStop_.store(false, std::memory_order_release);
    saveThread_ = std::thread([this] { saveLoop(); });
}

void EditStore::shutdown() {
    if (!saveThread_.joinable()) {
        saveDir_.clear();
        return;
    }
    flushDirty(); // letzte Änderungen noch einreihen
    saveStop_.store(true, std::memory_order_release);
    saveQueue_.notify_all();
    saveThread_.join();
    saveDir_.clear();
}

std::string EditStore::regionPath(int rx, int rz) const {
    return saveDir_ + "/r." + std::to_string(rx) + "." + std::to_string(rz) + ".edits";
}

void EditStore::set(int wx, int wy, int wz, BlockId block, uint8_t blockVolume) {
    if (wy < 0 || wy >= CHUNK_HEIGHT) return; // außerhalb der Weltsäule
    // Chunk-/Lokalzerlegung wie ChunkManager::setBlock (CHUNK_SIZE == 16).
    const int cx = wx >> 4;
    const int cz = wz >> 4;
    const int lx = wx & 0xF;
    const int lz = wz & 0xF;
    // ERST laden, dann schreiben — sonst überschriebe ein späteres Laden den Edit.
    ensureRegionLoadedForChunk(cx, cz);
    edits_[chunkKey(cx, cz)][localIndex(lx, wy, lz)] = {block, blockVolume};
    dirtyRegions_.insert(regionKey(regionOf(cx), regionOf(cz)));
}

bool EditStore::hasEdits(int cx, int cz) {
    ensureRegionLoadedForChunk(cx, cz);
    auto it = edits_.find(chunkKey(cx, cz));
    return it != edits_.end() && !it->second.empty();
}

std::vector<BlockEdit> EditStore::snapshotChunk(int cx, int cz) {
    ensureRegionLoadedForChunk(cx, cz);
    std::vector<BlockEdit> out;
    auto it = edits_.find(chunkKey(cx, cz));
    if (it == edits_.end()) return out;
    out.reserve(it->second.size());
    for (const auto& [idx, edit] : it->second)
        out.push_back(BlockEdit{idx, edit.block, edit.blockVolume});
    return out;
}

std::vector<AreaEdit> EditStore::snapshotArea(int cx0, int cz0, int cx1, int cz1) {
    std::vector<AreaEdit> out;
    for (int cz = cz0; cz <= cz1; ++cz) {
        for (int cx = cx0; cx <= cx1; ++cx) {
            ensureRegionLoadedForChunk(cx, cz);
            auto it = edits_.find(chunkKey(cx, cz));
            if (it == edits_.end()) continue;
            const int baseX = cx * CHUNK_SIZE;
            const int baseZ = cz * CHUNK_SIZE;
            for (const auto& [idx, edit] : it->second) {
                // localIdx = y*CS² + lz*CS + lx  (Layout wie Chunk::index)
                const int y   = idx / (CHUNK_SIZE * CHUNK_SIZE);
                const int rem = idx % (CHUNK_SIZE * CHUNK_SIZE);
                const int lz  = rem / CHUNK_SIZE;
                const int lx  = rem % CHUNK_SIZE;
                out.push_back(AreaEdit{baseX + lx, baseZ + lz,
                                       static_cast<uint16_t>(y), edit.block});
            }
        }
    }
    return out;
}

void EditStore::apply(std::vector<BlockId>& blocks, std::vector<Block_Data>& blockData,
                      const std::vector<BlockEdit>& edits) {
    bool needsBlockData = false;
    for (const BlockEdit& edit : edits) {
        if (edit.localIdx >= blocks.size()) continue;
        blocks[edit.localIdx] = edit.block;
        needsBlockData |= edit.block != Air && edit.blockVolume != 0xFF;
    }

    if (blockData.empty() && needsBlockData)
        blockData.assign(blocks.size(), Block_Data{});
    if (blockData.empty()) return;

    for (const BlockEdit& edit : edits)
        if (edit.localIdx < blockData.size())
            blockData[edit.localIdx].blockVolume = edit.blockVolume;
}

void EditStore::applyToChunk(std::vector<BlockId>& blocks, std::vector<Block_Data>& blockData,
                             int cx, int cz) {
    ensureRegionLoadedForChunk(cx, cz);
    auto it = edits_.find(chunkKey(cx, cz));
    if (it == edits_.end()) return;
    bool needsBlockData = false;
    for (const auto& [idx, edit] : it->second) {
        if (idx >= blocks.size()) continue;
        blocks[idx] = edit.block;
        needsBlockData |= edit.block != Air && edit.blockVolume != 0xFF;
    }

    if (blockData.empty() && needsBlockData)
        blockData.assign(blocks.size(), Block_Data{});
    if (blockData.empty()) return;

    for (const auto& [idx, edit] : it->second)
        if (idx < blockData.size())
            blockData[idx].blockVolume = edit.blockVolume;
}

void EditStore::ensureRegionLoaded(int rx, int rz) {
    const int64_t rk = regionKey(rx, rz);
    if (!loadedRegions_.insert(rk).second) return; // schon geladen (oder Datei fehlt)
    if (saveDir_.empty()) return;

    std::ifstream f(regionPath(rx, rz), std::ios::binary);
    if (!f) return; // noch nie gespeichert — leere Region ist der Normalfall

    std::vector<uint8_t> buf((std::istreambuf_iterator<char>(f)),
                             std::istreambuf_iterator<char>());
    size_t cur = 0;
    char magic[4];
    uint32_t version = 0;
    int32_t fileRx = 0, fileRz = 0;
    uint32_t chunkCount = 0;
    if (buf.size() < sizeof(magic) || std::memcmp(buf.data(), kMagic, sizeof(kMagic)) != 0) {
        std::cerr << "[EditStore] " << regionPath(rx, rz) << ": kein gültiger Header — übersprungen."
                  << std::endl;
        return;
    }
    cur += sizeof(magic);
    if (!readPod(buf, cur, version) || version < 1 || version > kVersion) {
        std::cerr << "[EditStore] " << regionPath(rx, rz) << ": Version " << version
                  << " nicht unterstützt (unterstützt 1 bis " << kVersion
                  << ") — übersprungen." << std::endl;
        return;
    }
    if (!readPod(buf, cur, fileRx) || !readPod(buf, cur, fileRz) ||
        !readPod(buf, cur, chunkCount)) return;

    for (uint32_t i = 0; i < chunkCount; ++i) {
        int32_t cx = 0, cz = 0;
        uint32_t count = 0;
        if (!readPod(buf, cur, cx) || !readPod(buf, cur, cz) || !readPod(buf, cur, count)) return;
        auto& chunkEdits = edits_[chunkKey(cx, cz)];
        for (uint32_t e = 0; e < count; ++e) {
            uint16_t idx = 0;
            uint8_t  blk = 0;
            if (!readPod(buf, cur, idx) || !readPod(buf, cur, blk)) return;
            uint8_t volume = 0xFF;
            if (version >= 2 && !readPod(buf, cur, volume)) return;
            chunkEdits[idx] = {static_cast<BlockId>(blk), volume};
        }
    }
}

std::vector<uint8_t> EditStore::serializeRegion(int rx, int rz) const {
    std::vector<uint8_t> out;
    out.insert(out.end(), kMagic, kMagic + sizeof(kMagic));
    writePod(out, kVersion);
    writePod(out, static_cast<int32_t>(rx));
    writePod(out, static_cast<int32_t>(rz));

    // Chunks dieser Region einsammeln (edits_ ist global gekeyt).
    std::vector<const std::pair<const int64_t,
        std::unordered_map<uint16_t, StoredBlockEdit>>*> mine;
    for (const auto& entry : edits_) {
        const int cx = static_cast<int>(entry.first >> 32);
        const int cz = static_cast<int>(static_cast<int32_t>(entry.first & 0xFFFFFFFF));
        if (regionOf(cx) == rx && regionOf(cz) == rz && !entry.second.empty())
            mine.push_back(&entry);
    }

    writePod(out, static_cast<uint32_t>(mine.size()));
    for (const auto* entry : mine) {
        const int cx = static_cast<int>(entry->first >> 32);
        const int cz = static_cast<int>(static_cast<int32_t>(entry->first & 0xFFFFFFFF));
        writePod(out, static_cast<int32_t>(cx));
        writePod(out, static_cast<int32_t>(cz));
        writePod(out, static_cast<uint32_t>(entry->second.size()));
        for (const auto& [idx, edit] : entry->second) {
            writePod(out, idx);
            writePod(out, static_cast<uint8_t>(edit.block));
            writePod(out, edit.blockVolume);
        }
    }
    return out;
}

void EditStore::flushDirty() {
    if (saveDir_.empty() || dirtyRegions_.empty()) return;
    for (int64_t rk : dirtyRegions_) {
        const int rx = static_cast<int>(rk >> 32);
        const int rz = static_cast<int>(static_cast<int32_t>(rk & 0xFFFFFFFF));
        // Serialisieren (Kopie) auf dem Update-Thread, Schreiben auf dem Save-Thread.
        saveQueue_.push(SaveJob{regionPath(rx, rz), serializeRegion(rx, rz)});
    }
    dirtyRegions_.clear();
}

void EditStore::saveLoop() {
    SaveJob job;
    // wait_and_pop liefert false, sobald Stop gesetzt UND die Queue leer ist →
    // ausstehende Jobs werden vorher noch geschrieben.
    while (saveQueue_.wait_and_pop(job, saveStop_)) {
        // Erst in eine .tmp schreiben, dann atomar ersetzen: ein Absturz mitten im
        // Schreiben darf die vorhandene Welt nicht zerstören.
        const std::string tmp = job.path + ".tmp";
        {
            std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
            if (!f) {
                std::cerr << "[EditStore] kann nicht schreiben: " << tmp << std::endl;
                continue;
            }
            f.write(reinterpret_cast<const char*>(job.bytes.data()),
                    static_cast<std::streamsize>(job.bytes.size()));
        }
        std::error_code ec;
        std::filesystem::rename(tmp, job.path, ec);
        if (ec) {
            std::filesystem::remove(job.path, ec);
            std::filesystem::rename(tmp, job.path, ec);
        }
        if (ec) std::cerr << "[EditStore] Ersetzen fehlgeschlagen: " << job.path << std::endl;
    }
}
