#pragma once
// Region-basierter Chunk-Mesh-Speicher (Phase 1 der Multi-km-Roadmap).
//
// Eine Region = 8×8 Chunks (64 Slots). Alle Chunk-Meshes einer Region teilen sich
// pro "Bucket" (textured / flat / points) EIN Buffer-Set (VBO + Slot-VBO + EBO) und
// werden mit EINEM glMultiDrawElementsBaseVertex bzw. glMultiDrawArrays gezeichnet,
// statt mit einem Draw-Call pro Chunk.
//
//  - Vertex-Daten bleiben im packed-uint32-Format des Meshers (unverändert).
//  - Ein paralleler 1-Byte-Vertex-Stream trägt den Chunk-Slot (0..63); der Shader
//    leitet den Chunk-Offset daraus arithmetisch ab → kein Uniform-Array nötig.
//  - Indices bleiben chunk-lokal (0-basiert); pro Sub-Draw hebt baseVertex sie an.
//    {count, firstIndex, baseVertex} mappt 1:1 auf das MDI-Command-Struct → der
//    spätere GL-4.3-Umstieg (Phase 7) tauscht nur die Submit-Funktion.
//  - First-Fit-Suballokation mit Padding: ein Einzelblock-Edit re-uploadet sein
//    Chunk-Mesh in place per glBufferSubData — kein Region-Rebuild.
//
// Threading wie MeshLibrary: enqueue() vom Update-Thread (ThreadSafeQueue), alles
// andere (processUploads, release*, regions()) nur auf dem Render-Thread.

#include <atomic>
#include <cstdint>
#include <unordered_map>
#include <vector>

#include <glad/glad.h>

#include "core/ThreadSafeQueue.h"
#include "../resources/MeshLibary/MeshLibrary.h"
#include "resources/MeshLibary/ChunkMeshLibrary.h"

namespace render {

inline constexpr int REGION_SIZE_CHUNKS = 8;   // 8×8 Chunks pro Region
inline constexpr int REGION_SLOT_COUNT  = 64;

// Element-Range innerhalb eines Buffers (Einheiten = Elemente, nicht Bytes).
struct Range {
    int first = 0;
    int count = 0;
};

// Fern-Region-Tiles liegen NICHT in Region-Buckets, sondern im gemeinsamen
// MDI-Pool (FarPoolEntry, ein glMultiDrawElementsIndirect für alle) — Buckets
// enthalten ausschließlich chunk-granulare Meshes.
// TransparentTri (Render-Layer TRANSPARENT): PARALLELER Strom pro Chunk-Slot —
// die Buckets 0..2 sind pro Slot exklusiv (LOD-Wechsel), Bucket 3 lebt daneben
// und wird in einem eigenen Blending-Pass (Pass T) gezeichnet.
enum class BucketKind : uint8_t { TexturedTri = 0, FlatTri = 1, Points = 2,
                                  TransparentTri = 3, COUNT = 4 };

// Belegung eines Chunk-Slots innerhalb eines Buckets.
struct SlotAlloc {
    Range verts;                    // allozierte (gepaddete) Vertex-Range; gilt auch für den Slot-VBO
    Range idx;                      // allozierte (gepaddete) Index-Range (leer bei Points)
    int   usedVerts = 0;            // tatsächlich gezeichnete Counts
    int   usedIdx   = 0;
    int   lodLevel  = -1;
    bool  farTile   = false;  // s. ChunkMeshUploadRequest::farTile
    int   minY = 0, maxY = 0;       // enge Y-Bounds fürs per-Slot-Frustum-Culling
    bool  live = false;
    // LOD-Cross-Fade: 0 = stabil (im Batch), +1 = neuer LOD blendet per Alpha ein,
    // -1 = alter LOD bleibt bis Fensterende sichtbar, dann Release.
    // fadeStart = glfwGetTime() beim Swap; Draw/advanceFades leiten den Anteil ab.
    int    fadeDir   = 0;
    double fadeStart = 0.0;
    // Alpha-Einblenden beim ERSTEN Erscheinen des Chunks (nicht bei Re-Mesh/
    // LOD-Wechsel — der Chunk war da schon sichtbar). > 0 = läuft; advanceFades
    // nullt es, sobald das Fenster durch ist, und der Slot fällt aus dem
    // Blending-Sub-Pass zurück in den opaken Batch-Hotpath.
    double appearStart = 0.0;
};

// Reiner CPU-First-Fit-Allocator über Element-Ranges — kein GL, unit-testbar.
// free_ ist nach `first` sortiert und benachbarte Ranges sind verschmolzen.
struct FreeListAllocator {
    std::vector<Range> free_;
    int capacity = 0;

    void reset(int cap);
    void onGrown(int newCap);   // hängt den neuen Tail als freie Range an
    int  alloc(int count);      // Element-Offset oder -1 = Buffer muss wachsen
    void release(Range r);      // gibt frei und verschmilzt Nachbarn
    int  freeTotal() const;
};

// Vorgänger-Allokation eines Slots, die während eines Cross-Fades noch VOLL
// DECKEND weitergezeichnet wird. Nötig, wenn der neue Mesh im SELBEN Bucket
// landet (LOD 0↔1↔3 innerhalb von TexturedTri, Fernband-Übernahme innerhalb von
// FlatTri): dort ersetzte uploadIntoSlot den Mesh bisher in-place, es gab also
// kein altes Mesh mehr, über das der neue einblenden konnte → sichtbarer Sprung.
// Beim Bucket-WECHSEL braucht es das nicht — da lebt der alte Slot im alten
// Bucket ohnehin weiter (fadeDir < 0).
struct OutgoingSlot {
    Range  verts, idx;
    int    usedVerts = 0, usedIdx = 0;
    int    slot      = 0;   // für Frustum-Trim + Slot-VBO-Index (unverändert gültig)
    int    minY = 0, maxY = 0;
    double fadeStart = 0.0;
};

struct RegionBucket {
    GLuint vao = 0, vboVerts = 0, vboSlots = 0, vboMorphY2 = 0, vboEdge = 0, ebo = 0;
    FreeListAllocator vertAlloc, idxAlloc;
    SlotAlloc slots[REGION_SLOT_COUNT];
    // Auslaufende Vorgänger (s. OutgoingSlot). Nur während eines Fades belegt,
    // im Regelfall leer — deshalb ein vector statt eines zweiten 64er-Arrays.
    std::vector<OutgoingSlot> outgoing;
    int liveCount = 0;

    // Per-Frame-Submit-Scratch (vom Draw-Pfad befüllt; vermeidet Re-Allokationen).
    std::vector<GLsizei>     counts;
    std::vector<const void*> idxOffsets; // Byte-Offsets in den EBO
    std::vector<GLint>       baseVerts;
    std::vector<GLint>       firsts;     // nur Points (glMultiDrawArrays)
};

// Fern-Region-Pool-Eintrag (Phase 7 light): ALLE Region-Tiles teilen sich EIN
// Buffer-Set und werden mit einem glMultiDrawElementsIndirect gezeichnet.
// Ranges sind Element-Offsets in den Pool-Buffern (MDI-firstIndex = idx.first!).
struct FarPoolEntry {
    Range verts, idx;
    int   usedVerts = 0, usedIdx = 0;
    int   minY = 0, maxY = 0;            // enge Y-Bounds fürs Frustum-Culling
    int   regionX = 0, regionZ = 0;
    bool  live = false;
};

struct Region {
    int regionX = 0, regionZ = 0;        // Region-Koordinaten (Chunk-Koord >> 3)
    RegionBucket buckets[static_cast<int>(BucketKind::COUNT)];
    int minY = 0, maxY = 0;              // aggregiert über alle Live-Slots
    int chunkCount = 0;                  // Live-Chunks über alle Buckets

    // Occlusion-State (1 Query pro Region, Pendant zu OcclState im Chunk-Pfad).
    GLuint   query = 0;
    bool     visible = true;
    bool     pending = false;
    unsigned occludedResults = 0; // consecutive zero-sample results
    unsigned lastSeen = 0;
};

class RegionMeshStore {
public:
    static void setEnabled(bool on) { enabled_ = on; }
    static bool enabled() { return enabled_; }

    // ── LOD-Cross-Fade (Nahband, Alpha) ──────────────────────────────────────
    // An/aus + Fensterlänge werden in TerrainWorld::setUpWorld aus game.json
    // gesetzt (lodFadeSeconds). Aus ⇒ exakt altes Verhalten (Swap = sofortiger
    // Slot-Release in uploadOne, kein Fade).
    static void  setLodCrossFade(bool on) { crossFade_ = on; }
    static bool  lodCrossFade() { return crossFade_; }
    static void  setLodFadeSeconds(float s) { fadeSeconds_ = s; }
    static float lodFadeSeconds() { return fadeSeconds_; }

    // ── Einblenden neuer Chunks (Alpha 0 → 1) ────────────────────────────────
    // Unabhängig vom LOD-Cross-Fade: greift beim ersten Erscheinen eines Chunks,
    // nicht beim LOD-Swap. 0 = aus (Chunks poppen wie früher sofort auf).
    static void  setAppearFadeSeconds(float s) { appearSeconds_ = s; }
    static float appearFadeSeconds() { return appearSeconds_; }

    // ── Upload-Zeitbudget pro Frame (Millisekunden) ──────────────────────────
    // Das Meshing läuft auf Worker-Threads, der GPU-Upload MUSS aber auf dem
    // Render-Thread laufen (nur der hat den GL-Kontext) — und er ist nicht bloß
    // ein memcpy: glBufferData legt Speicher an, glDeleteBuffers gibt Buffer frei,
    // die noch in Draws referenziert sind, und glBufferSubData schreibt in Buffer,
    // aus denen die GPU gerade zeichnet. Alles drei synchronisiert der Treiber.
    // Ein Byte-Budget schätzt diese Kosten schlecht; deshalb wird zusätzlich nach
    // gemessener Zeit abgeschnitten. 0 = aus (nur Byte-Budget wie früher).
    static void  setUploadMsBudget(float ms) { uploadMsBudget_ = ms; }
    static float uploadMsBudget() { return uploadMsBudget_; }
    // Render-Thread: laufende Fades altern lassen — fertige Fade-OUTs freigeben,
    // fertige Fade-INs stabilisieren. Pro Frame VOR dem Zeichnen aufrufen (läuft
    // auch bei ausgeschaltetem Cross-Fade, um in-flight-Fades sauber zu leeren).
    static void  advanceFades(double now);

    // Update-Thread: Mesh-Ergebnis einreihen (Routing in commitChunkResults).
    static void enqueue(ChunkMeshUploadRequest req);

    // Render-Thread: Uploads mit Byte-Budget verarbeiten (Muster wie
    // MeshLibrary::handleChunkMeshUploads) + gelegentliche Bucket-Kompaktierung.
    static void processUploads(size_t maxBytes, int camCX, int camCZ);

    // Update-Thread-lesbar: noch nicht auf der GPU gelandete Uploads (Queue +
    // Budget-Überhang). Dedup-Replacements und Uploads werden atomar abgezogen.
    // Gate für die Fern-Region-Freigabe in ChunkManager::updateFarRegions.
    static size_t pendingUploadCount() { return pendingCount_.load(std::memory_order_relaxed); }

    // Render-Thread: Chunk/Region freigeben (LOD-Migration, Unload).
    static void releaseChunk(int cx, int cz);
    static void releaseRegion(int64_t regionKey);

    static std::unordered_map<int64_t, Region>& regions() { return regions_; }

    static int64_t regionKeyFor(int cx, int cz) {
        return (static_cast<int64_t>(cx >> 3) << 32) |
               static_cast<uint32_t>(cz >> 3);
    }
    static int slotFor(int cx, int cz) {           // Slot-Layout: z*8 + x
        return (cz & 7) * REGION_SIZE_CHUNKS + (cx & 7);
    }
    static BucketKind kindForLod(int lod) {
        if (lod >= CHUNK_POINT_LOD)        return BucketKind::Points;
        if (lod >  CHUNK_TEXTURE_MAX_LOD)  return BucketKind::FlatTri;
        return BucketKind::TexturedTri;
    }

    // ── Fern-Region-Pool (Phase 7 light) — Render-Thread only ────────────────
    // Upload/Release werden von uploadOne (regionTile-Requests) gerufen; der
    // Draw-Pfad baut pro Frame Commands+Origins und zeichnet mit EINEM MDI-Call.
    static void farPoolUpload(const ChunkMeshUploadRequest& req);
    static void farPoolRelease(int64_t regionKey);
    static std::unordered_map<int64_t, FarPoolEntry>& farPoolEntries() { return farEntries_; }
    static void farPoolBind();   // Pool-VAO + GL_DRAW_INDIRECT_BUFFER binden
    // Per-Frame-Daten in PERSISTENTE Buffer schreiben (glBufferSubData, KEIN
    // Orphaning — das provozierte Treiber-Races: Commands/Origins einen Frame
    // versetzt → Fern-Tiles an falschen Positionen = Flackern). count = Commands;
    // origins = vec3-Array, cmds = DrawElementsIndirectCommand-Array (20 B).
    static void farPoolStream(const void* origins, const void* cmds, int count);

    // MDI-Modus (true) vs. Fallback-Loop mit Current-Value-Origin (false, Diagnose/
    // alte Treiber). VOR dem ersten Pool-Upload setzen (bestimmt das VAO-Layout).
    static void setFarPoolMDI(bool on) { farPoolMdi_ = on; }
    static bool farPoolMDI() { return farPoolMdi_; }

    // Gesamt-GPU-Bytes aller Region-Buffer (für DrawStats-Log).
    static size_t gpuBytes();

private:
    static void uploadOne(ChunkMeshUploadRequest& req);
    static void ensureBucketInit(RegionBucket& b, BucketKind kind);
    static void releaseSlot(Region& region, RegionBucket& b, int slot);
    static void growBuffer(RegionBucket& b, bool vertexSide, int neededElems);
    static void maybeCompactSome();      // max. 1 Bucket-Kompaktierung pro Frame
    static void compactBucket(RegionBucket& b);
    static void rebuildVao(RegionBucket& b);
    static void refreshRegionBounds(Region& region);
    static void destroyBucketGL(RegionBucket& b);

    static void farPoolInit();
    static void farPoolGrow(bool vertexSide, int neededElems);
    static void farPoolRebuildVao();

    // Gemeinsamer Alloc/Upload-Pfad für einen Chunk-Slot (Opaque- UND
    // Transparent-Strom nutzen dieselbe Mechanik, nur andere Buckets).
    static void uploadIntoSlot(Region& region, RegionBucket& b, BucketKind kind,
                               int slot, const std::vector<uint32_t>& verts,
                               const std::vector<uint16_t>& morphY2,
                               const std::vector<uint8_t>& edgeMask,
                               const std::vector<uint32_t>& indices,
                               int lodLevel, int minY, int maxY, bool keepOld);
    // Gibt alle auslaufenden Vorgänger eines Buckets frei (bzw. nur die eines
    // Slots, wenn slot >= 0). Nach dem Fade-Fenster, beim Slot-Release und VOR
    // jeder Kompaktierung — compactBucket baut den Allocator neu auf und kennt
    // nur Live-Slots, eine überlebende Outgoing-Range zeigte danach ins Leere.
    static void releaseOutgoing(RegionBucket& b, int slot = -1);

    static bool enabled_;
    static bool  crossFade_;      // LOD-Cross-Fade global an/aus
    static float fadeSeconds_;    // Cross-Fade-Fensterlänge (Sekunden)
    static float appearSeconds_;  // Einblend-Fensterlänge neuer Chunks (Sekunden)
    static float uploadMsBudget_; // s. setUploadMsBudget
    static ThreadSafeQueue<ChunkMeshUploadRequest> uploadQueue_;
    static std::vector<ChunkMeshUploadRequest>     pending_;   // Budget-Überhang
    static std::atomic<size_t>                     pendingCount_; // s. pendingUploadCount()
    static std::unordered_map<int64_t, Region>     regions_;
    static std::vector<uint16_t>                   slotLodScratch_;
    static size_t compactCursor_;        // Round-Robin über Regionen

    // Frame-lokale Kopier-Buchhaltung (L1): Growth/Compaction kopieren ganze
    // Buffer per glCopyBufferSubData auf dem Render-Thread und liefen bisher AM
    // Budget vorbei → Burst-Hitches beim Nachladen. processUploads setzt beide
    // pro Frame zurück, zählt die Kopier-Bytes gegen das Upload-Budget und lässt
    // pro Frame höchstens EINE Growth zu (danach bricht die Upload-Schleife ab,
    // Rest wartet auf den nächsten Frame).
    static size_t frameCopyBytes_;
    static int    frameGrowths_;

    // Fern-Region-Pool (ein Buffer-Set für alle Region-Tiles).
    static GLuint farVao_, farVboVerts_, farEbo_, farVboOrigins_, farIndirect_;
    static FreeListAllocator farVertAlloc_, farIdxAlloc_;
    static std::unordered_map<int64_t, FarPoolEntry> farEntries_;
    static bool farPoolMdi_;
    static int  farStreamCap_;   // Kapazität von Origins/Indirect in Commands
};

} // namespace render
