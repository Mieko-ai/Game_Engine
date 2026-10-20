#pragma once
// Edit-Delta-Store: Blockänderungen unabhängig von der Chunk-Lebensdauer, inkl.
// Persistenz auf Platte.
//
// Warum: unloadDistantChunks löscht Chunks ersatzlos ("Once dropped, a chunk is only
// restored by a fresh load"), und beim Zurückkommen wird rein aus der Dichtefunktion
// neu generiert — jede Bauarbeit ging damit beim Weggehen verloren. Der Store hält die
// Deltas dauerhaft; bei der (Neu-)Generierung werden sie über das prozedurale Terrain
// gelegt und sind damit autoritativ.
//
// Thread-Contract:
//  - Store-Zustand (edits_/loaded_/dirty_): UPDATE-THREAD ONLY, wie chunks_/farState_.
//  - Loader-Worker fassen ihn NIE an — sie bekommen Kopien im Request (snapshotChunk),
//    exakt nach dem Muster von blocksCopy/NeighborMasks. Kein Lock im Mesher.
//  - Datei-I/O beim SCHREIBEN läuft auf einem eigenen Save-Thread (fertig serialisierte
//    Byte-Puffer über eine Queue) — nie auf Update-/Render-Thread.
//  - Lesen (ensureRegionLoaded) passiert synchron auf dem Update-Thread; die Dateien
//    sind klein und werden pro Region genau einmal gelesen.

#include <atomic>
#include <cstdint>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "Chunk.h" // BlockId, CHUNK_SIZE, CHUNK_HEIGHT
#include "core/ThreadSafeQueue.h"

// Eine Blockänderung innerhalb eines Chunks. localIdx == Chunk::index(x,y,z)
// (y*CS² + z*CS + x) und passt in 16 Bit (16·16·128 = 32768). block 0 = abgebaut.
struct BlockEdit {
    uint16_t localIdx   = 0;
    BlockId  block      = 0;
    uint8_t  blockVolume = 0xFF;
};

// Edit in WELTkoordinaten — für Fern-Builds, die ganze Bereiche (Tile/Region)
// abdecken und nicht chunk-lokal indizieren können.
struct AreaEdit {
    int32_t  wx = 0, wz = 0;
    uint16_t y     = 0;
    BlockId  block = 0;
};

struct StoredBlockEdit {
    BlockId block = 0;
    uint8_t blockVolume = 0xFF;
};

class EditStore {
public:
    // Eine Save-Datei deckt REGION_CHUNKS² Chunks ab — sonst entstünden bei großen
    // Welten Millionen Kleindateien.
    static constexpr int REGION_CHUNKS = 32;

    ~EditStore();

    // Chunk-Key-Schema identisch zu ChunkManager::key (cx<<32 | cz).
    static int64_t chunkKey(int cx, int cz) {
        return (static_cast<int64_t>(cx) << 32) | static_cast<uint32_t>(cz);
    }
    static uint16_t localIndex(int lx, int y, int lz) {
        return static_cast<uint16_t>(y * CHUNK_SIZE * CHUNK_SIZE + lz * CHUNK_SIZE + lx);
    }
    static int regionOf(int c) { return c >= 0 ? c / REGION_CHUNKS
                                               : -((-c + REGION_CHUNKS - 1) / REGION_CHUNKS); }

    // Speicherort setzen und Save-Thread starten. Leerer Pfad = Persistenz aus
    // (reiner In-Memory-Betrieb, z. B. für Tests).
    void init(std::string saveDir);
    // Restliche Dirty-Regionen schreiben und den Save-Thread beenden.
    void shutdown();

    // Edit in Weltkoordinaten eintragen; ein früherer Edit derselben Zelle wird ersetzt.
    // y außerhalb [0, CHUNK_HEIGHT) wird ignoriert.
    void set(int wx, int wy, int wz, BlockId block, uint8_t blockVolume = 0xFF);

    bool hasEdits(int cx, int cz);

    // Kopie der Edits eines Chunks für einen Load-Request (Worker-seitig anwendbar).
    std::vector<BlockEdit> snapshotChunk(int cx, int cz);

    // Kopie aller Edits im Chunk-Rechteck [cx0..cx1] × [cz0..cz1] in WELTkoordinaten —
    // für Fern-Tile-/Region-Builds. Edits sind dünn besetzt, das bleibt klein.
    std::vector<AreaEdit> snapshotArea(int cx0, int cz0, int cx1, int cz1);

    // Edits auf ein rohes Block-Array legen (Layout wie Chunk::index). Rein statisch,
    // damit die Worker sie ohne Store-Zugriff auf ihren Snapshot anwenden können.
    static void apply(std::vector<BlockId>& blocks, std::vector<Block_Data>& blockData,
                      const std::vector<BlockEdit>& edits);

    // Wie apply(), aber direkt aus dem Store und ohne Snapshot-Allokation — für den
    // Commit-Pfad (trägt zwischen Enqueue und Commit eingetroffene Edits nach).
    void applyToChunk(std::vector<BlockId>& blocks, std::vector<Block_Data>& blockData,
                      int cx, int cz);

    // Update-Thread: geänderte Regionen serialisieren und an den Save-Thread geben.
    // Günstig genug für einen Autosave-Takt (nur Dirty-Regionen, dünn besetzt).
    void flushDirty();

    std::size_t editedChunkCount() const { return edits_.size(); }

private:
    struct SaveJob {
        std::string          path;
        std::vector<uint8_t> bytes;
    };

    static int64_t regionKey(int rx, int rz) {
        return (static_cast<int64_t>(rx) << 32) | static_cast<uint32_t>(rz);
    }
    std::string regionPath(int rx, int rz) const;
    // Lädt die Region-Datei einmalig; markiert die Region auch dann als geladen,
    // wenn keine Datei existiert (sonst würde jeder Zugriff erneut probieren).
    void ensureRegionLoaded(int rx, int rz);
    void ensureRegionLoadedForChunk(int cx, int cz) {
        ensureRegionLoaded(regionOf(cx), regionOf(cz));
    }
    std::vector<uint8_t> serializeRegion(int rx, int rz) const;
    void saveLoop();

    std::unordered_map<int64_t, std::unordered_map<uint16_t, StoredBlockEdit>> edits_;
    std::unordered_set<int64_t> loadedRegions_;
    std::unordered_set<int64_t> dirtyRegions_;

    std::string                 saveDir_;
    ThreadSafeQueue<SaveJob>    saveQueue_;
    std::thread                 saveThread_;
    std::atomic<bool>           saveStop_{false};
};
