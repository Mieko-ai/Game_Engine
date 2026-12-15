#include "RegionMeshStore.h"
#include "DrawStats.h"

#include "world/Chunk.h" // CHUNK_HEIGHT

#define GLFW_INCLUDE_NONE   // glfwGetTime nur für die Cross-Fade-Uhr; kein GL-Header-Konflikt mit glad
#include <GLFW/glfw3.h>

#include <algorithm>
#include <cstdlib>

namespace render {

bool                                    RegionMeshStore::enabled_ = false;
bool                                    RegionMeshStore::crossFade_ = false;
float                                   RegionMeshStore::fadeSeconds_ = 0.35f;
float                                   RegionMeshStore::appearSeconds_{0.5f};
float                                   RegionMeshStore::uploadMsBudget_{2.0f};
ThreadSafeQueue<ChunkMeshUploadRequest> RegionMeshStore::uploadQueue_;
std::vector<ChunkMeshUploadRequest>     RegionMeshStore::pending_;
std::atomic<size_t>                     RegionMeshStore::pendingCount_{0};
std::unordered_map<int64_t, Region>     RegionMeshStore::regions_;
std::vector<uint16_t>                   RegionMeshStore::slotLodScratch_;
size_t                                  RegionMeshStore::compactCursor_ = 0;
size_t                                  RegionMeshStore::frameCopyBytes_ = 0;
int                                     RegionMeshStore::frameGrowths_   = 0;

GLuint RegionMeshStore::farVao_        = 0;
GLuint RegionMeshStore::farVboVerts_   = 0;
GLuint RegionMeshStore::farEbo_        = 0;
GLuint RegionMeshStore::farVboOrigins_ = 0;
GLuint RegionMeshStore::farIndirect_   = 0;
FreeListAllocator                          RegionMeshStore::farVertAlloc_;
FreeListAllocator                          RegionMeshStore::farIdxAlloc_;
std::unordered_map<int64_t, FarPoolEntry>  RegionMeshStore::farEntries_;
bool   RegionMeshStore::farPoolMdi_   = true;
int    RegionMeshStore::farStreamCap_ = 0;

namespace {
// Allokations-Granularität: Ranges werden aufgerundet, damit ein re-gemeshter
// Chunk ähnlicher Größe seine Range in place wiederverwendet (kein Realloc).
constexpr int PAD_VERTS = 64;
constexpr int PAD_IDX   = 96;

// Initialkapazitäten (Elemente) je Bucket-Art — nahe Texture-Buckets sind groß,
// ferne Flat-/Point-Buckets klein; Wachstum verdoppelt bei Bedarf.
// Flat/Points seit Phase 3 halbiert: lod-6-Tiles brauchen ~2,5k Verts/Region,
// lod-4/5-Regionen wachsen ohnehin per Verdopplung (einmalig pro Region).
// TransparentTri startet winzig — die meisten Regionen haben kein Wasser/Glas.
// TexturedTri (nur Nahband-Regionen) startet großzügig, damit eine sich füllende
// 8×8-Nahregion ohne mehrfaches Verdoppeln auskommt (jede Verdopplung kopiert den
// ganzen Buffer per glCopyBufferSubData → Render-Thread-Spike). Flat/Points/
// Transparent bleiben klein (viele, meist leere Fernregionen — VRAM-schonend).
int initialVertCap(BucketKind k) { return k == BucketKind::TexturedTri ? 65536
                                        : k == BucketKind::TransparentTri ? 2048 : 4096; }
int initialIdxCap(BucketKind k)  { return k == BucketKind::Points ? 0
                                        : k == BucketKind::TexturedTri ? 98304
                                        : k == BucketKind::TransparentTri ? 3072 : 6144; }

int roundUpTo(int v, int g) { return ((v + g - 1) / g) * g; }

// Kompaktieren lohnt erst ab dieser Kapazität (kleine Buckets: Verschnitt egal).
constexpr int COMPACT_MIN_CAP_ELEMS = 65536;
} // namespace

// ─── FreeListAllocator (reines CPU-Bookkeeping) ─────────────────────────────

void FreeListAllocator::reset(int cap) {
    capacity = cap;
    free_.clear();
    if (cap > 0) free_.push_back({0, cap});
}

void FreeListAllocator::onGrown(int newCap) {
    int old = capacity;
    capacity = newCap;
    if (newCap > old) release({old, newCap - old});
}

int FreeListAllocator::alloc(int count) {
    for (size_t i = 0; i < free_.size(); ++i) {
        if (free_[i].count < count) continue;
        int first = free_[i].first;
        free_[i].first += count;
        free_[i].count -= count;
        if (free_[i].count == 0) free_.erase(free_.begin() + static_cast<std::ptrdiff_t>(i));
        return first;
    }
    return -1;
}

void FreeListAllocator::release(Range r) {
    if (r.count <= 0) return;
    // Einfügeposition nach `first` suchen, dann mit Vorgänger/Nachfolger verschmelzen.
    auto it = std::lower_bound(free_.begin(), free_.end(), r,
                               [](const Range& a, const Range& b) { return a.first < b.first; });
    it = free_.insert(it, r);
    // mit Nachfolger verschmelzen
    if (it + 1 != free_.end() && it->first + it->count == (it + 1)->first) {
        it->count += (it + 1)->count;
        it = free_.erase(it + 1) - 1;
    }
    // mit Vorgänger verschmelzen
    if (it != free_.begin() && (it - 1)->first + (it - 1)->count == it->first) {
        (it - 1)->count += it->count;
        free_.erase(it);
    }
}

int FreeListAllocator::freeTotal() const {
    int total = 0;
    for (const Range& r : free_) total += r.count;
    return total;
}

// ─── GL-Helfer ───────────────────────────────────────────────────────────────

namespace {
GLuint makeBuffer(size_t bytes) {
    GLuint buf = 0;
    glGenBuffers(1, &buf);
    glBindBuffer(GL_COPY_WRITE_BUFFER, buf);
    glBufferData(GL_COPY_WRITE_BUFFER, static_cast<GLsizeiptr>(bytes), nullptr, GL_DYNAMIC_DRAW);
    return buf;
}

// SubData über GL_COPY_WRITE_BUFFER: berührt weder GL_ARRAY_BUFFER- noch die im
// VAO gespeicherte GL_ELEMENT_ARRAY_BUFFER-Bindung.
void subData(GLuint buf, size_t byteOffset, size_t bytes, const void* data) {
    drawstats::frameUploadBytes += bytes;
    glBindBuffer(GL_COPY_WRITE_BUFFER, buf);
    glBufferSubData(GL_COPY_WRITE_BUFFER, static_cast<GLintptr>(byteOffset),
                    static_cast<GLsizeiptr>(bytes), data);
}

void copyBuffer(GLuint src, GLuint dst, size_t srcOff, size_t dstOff, size_t bytes) {
    if (bytes == 0) return;
    drawstats::frameUploadBytes += bytes;
    glBindBuffer(GL_COPY_READ_BUFFER, src);
    glBindBuffer(GL_COPY_WRITE_BUFFER, dst);
    glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER,
                        static_cast<GLintptr>(srcOff), static_cast<GLintptr>(dstOff),
                        static_cast<GLsizeiptr>(bytes));
}
} // namespace

// ─── RegionMeshStore ─────────────────────────────────────────────────────────

void RegionMeshStore::enqueue(ChunkMeshUploadRequest req) {
    pendingCount_.fetch_add(1, std::memory_order_relaxed);
    uploadQueue_.push(std::move(req));
}

void RegionMeshStore::rebuildVao(RegionBucket& b) {
    // Zentrale Stelle für ALLE VAO-Bindings: muss nach jedem Buffer-Neuanlegen
    // (Growth/Kompaktierung) erneut laufen, weil die Buffer-Namen wechseln.
    if (!b.vao) glGenVertexArrays(1, &b.vao);
    glBindVertexArray(b.vao);

    glBindBuffer(GL_ARRAY_BUFFER, b.vboVerts);
    glEnableVertexAttribArray(0);
    glVertexAttribIPointer(0, 1, GL_UNSIGNED_INT, sizeof(uint32_t), nullptr);

    // Slot/LOD-Stream: beide Werte sind pro Vertex gespeichert, damit ein
    // auslaufendes Same-Bucket-Mesh seinen eigenen LOD-Morph behält.
    glBindBuffer(GL_ARRAY_BUFFER, b.vboSlots);
    glEnableVertexAttribArray(1);
    glVertexAttribIPointer(1, 1, GL_UNSIGNED_SHORT, sizeof(uint16_t), nullptr);

    glBindBuffer(GL_ARRAY_BUFFER, b.vboMorphY2);
    glEnableVertexAttribArray(2);
    glVertexAttribIPointer(2, 1, GL_UNSIGNED_SHORT, sizeof(uint16_t), nullptr);

    // Kantenmaske fuers Rand-Overlay: 1 Byte pro Vertex, 0 = kein Rand.
    glBindBuffer(GL_ARRAY_BUFFER, b.vboEdge);
    glEnableVertexAttribArray(3);
    glVertexAttribIPointer(3, 1, GL_UNSIGNED_BYTE, sizeof(uint8_t), nullptr);

    if (b.ebo) glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, b.ebo);
    glBindVertexArray(0);
}

void RegionMeshStore::ensureBucketInit(RegionBucket& b, BucketKind kind) {
    if (b.vboVerts) return;
    int vCap = initialVertCap(kind);
    int iCap = initialIdxCap(kind);
    b.vboVerts = makeBuffer(static_cast<size_t>(vCap) * sizeof(uint32_t));
    b.vboSlots = makeBuffer(static_cast<size_t>(vCap) * sizeof(uint16_t));
    b.vboMorphY2 = makeBuffer(static_cast<size_t>(vCap) * sizeof(uint16_t));
    b.vboEdge    = makeBuffer(static_cast<size_t>(vCap) * sizeof(uint8_t));
    b.vertAlloc.reset(vCap);
    if (iCap > 0) {
        b.ebo = makeBuffer(static_cast<size_t>(iCap) * sizeof(uint32_t));
        b.idxAlloc.reset(iCap);
    }
    rebuildVao(b);
}

void RegionMeshStore::growBuffer(RegionBucket& b, bool vertexSide, int neededElems) {
    if (vertexSide) {
        int oldCap = b.vertAlloc.capacity;
        int newCap = std::max(oldCap * 2, oldCap + roundUpTo(neededElems, PAD_VERTS));
        // Vertex- und Slot-Buffer wachsen gemeinsam (gleiche Element-Indizes).
        GLuint newVerts = makeBuffer(static_cast<size_t>(newCap) * sizeof(uint32_t));
        GLuint newSlots = makeBuffer(static_cast<size_t>(newCap) * sizeof(uint16_t));
        GLuint newMorph = makeBuffer(static_cast<size_t>(newCap) * sizeof(uint16_t));
        GLuint newEdge  = makeBuffer(static_cast<size_t>(newCap) * sizeof(uint8_t));
        copyBuffer(b.vboVerts, newVerts, 0, 0, static_cast<size_t>(oldCap) * sizeof(uint32_t));
        copyBuffer(b.vboSlots, newSlots, 0, 0, static_cast<size_t>(oldCap) * sizeof(uint16_t));
        copyBuffer(b.vboMorphY2, newMorph, 0, 0, static_cast<size_t>(oldCap) * sizeof(uint16_t));
        copyBuffer(b.vboEdge, newEdge, 0, 0, static_cast<size_t>(oldCap) * sizeof(uint8_t));
        glDeleteBuffers(1, &b.vboVerts);
        glDeleteBuffers(1, &b.vboSlots);
        glDeleteBuffers(1, &b.vboMorphY2);
        glDeleteBuffers(1, &b.vboEdge);
        b.vboVerts = newVerts;
        b.vboSlots = newSlots;
        b.vboMorphY2 = newMorph;
        b.vboEdge  = newEdge;
        b.vertAlloc.onGrown(newCap);
        constexpr size_t kVertexStreamBytes =
            sizeof(uint32_t) + 2 * sizeof(uint16_t) + sizeof(uint8_t);
        frameCopyBytes_ += static_cast<size_t>(oldCap) * kVertexStreamBytes;
        drawstats::frameUploadBytes += static_cast<size_t>(oldCap) * kVertexStreamBytes;
    } else {
        int oldCap = b.idxAlloc.capacity;
        int newCap = std::max(std::max(oldCap * 2, oldCap + roundUpTo(neededElems, PAD_IDX)), PAD_IDX);
        GLuint newEbo = makeBuffer(static_cast<size_t>(newCap) * sizeof(uint32_t));
        if (b.ebo) {
            copyBuffer(b.ebo, newEbo, 0, 0, static_cast<size_t>(oldCap) * sizeof(uint32_t));
            glDeleteBuffers(1, &b.ebo);
        }
        b.ebo = newEbo;
        b.idxAlloc.onGrown(newCap);
        frameCopyBytes_ += static_cast<size_t>(oldCap) * sizeof(uint32_t);
        drawstats::frameUploadBytes += static_cast<size_t>(oldCap) * sizeof(uint32_t);
    }
    ++frameGrowths_;
    ++drawstats::frameGrowths;
    rebuildVao(b); // Buffer-Namen haben gewechselt → VAO neu spezifizieren
}

void RegionMeshStore::releaseOutgoing(RegionBucket& b, int slot) {
    for (auto it = b.outgoing.begin(); it != b.outgoing.end(); ) {
        if (slot >= 0 && it->slot != slot) { ++it; continue; }
        b.vertAlloc.release(it->verts);
        if (it->idx.count > 0) b.idxAlloc.release(it->idx);
        it = b.outgoing.erase(it);
    }
}

void RegionMeshStore::releaseSlot(Region& region, RegionBucket& b, int slot) {
    releaseOutgoing(b, slot);
    SlotAlloc& sa = b.slots[slot];
    if (!sa.live) return;
    b.vertAlloc.release(sa.verts);
    if (sa.idx.count > 0) b.idxAlloc.release(sa.idx);
    sa = SlotAlloc{};
    --b.liveCount;
    --region.chunkCount;
}

void RegionMeshStore::refreshRegionBounds(Region& region) {
    int mn = CHUNK_HEIGHT, mx = 0;
    bool any = false;
    for (const RegionBucket& b : region.buckets) {
        if (b.liveCount == 0) continue;
        for (const SlotAlloc& sa : b.slots) {
            if (!sa.live) continue;
            mn = std::min(mn, sa.minY);
            mx = std::max(mx, sa.maxY);
            any = true;
        }
        for (const OutgoingSlot& os : b.outgoing) { // werden noch gezeichnet
            mn = std::min(mn, os.minY);
            mx = std::max(mx, os.maxY);
            any = true;
        }
    }
    region.minY = any ? mn : 0;
    region.maxY = any ? mx : 0;
}

void RegionMeshStore::uploadOne(ChunkMeshUploadRequest& req) {
    // ── Fern-Region-Tile (Phase 7): in den gemeinsamen MDI-Pool statt in einen
    // Region-Bucket. Bewusst VOR dem regions_[rk]-Zugriff — rein-ferne Regionen
    // bekommen kein Region-Struct mehr (kein Bucket, keine Query, kein Bookkeeping).
    if (req.regionTile) {
        const int64_t frk = regionKeyFor(req.chunkX, req.chunkZ);
        if (req.vertices.empty()) {
            // Leer-Upload = explizite Freigabe (Chunk-Tile-Übernahme abgeschlossen, D2).
            farPoolRelease(frk);
            return;
        }
        farPoolUpload(req);

        // lod-7-Chunk-Leftovers der Region räumen — aber nur, wenn sie überhaupt
        // ein Region-Struct hat. lod<=6-Slots bleiben unangetastet: ein SPÄTES
        // Region-Tile darf frisch migrierte Übernahme-Tiles/Nahband-Meshes nicht
        // wegwischen — die lädt nichts nach (farState_ sieht gesund aus) →
        // dauerhafte Löcher.
        auto rit = regions_.find(frk);
        if (rit != regions_.end()) {
            Region& region = rit->second;
            for (RegionBucket& cb : region.buckets) {
                for (int s = 0; s < REGION_SLOT_COUNT; ++s)
                    if (cb.slots[s].live && cb.slots[s].lodLevel == 7)
                        releaseSlot(region, cb, s);
                if (cb.liveCount == 0 && (cb.vao || cb.vboVerts)) destroyBucketGL(cb);
            }
            refreshRegionBounds(region);
        }
        return;
    }

    int64_t rk = regionKeyFor(req.chunkX, req.chunkZ);
    Region& region = regions_[rk];
    region.regionX = req.chunkX >> 3;
    region.regionZ = req.chunkZ >> 3;
    const int slot = slotFor(req.chunkX, req.chunkZ);

    // ── Opaque-Strom (SOLID+CUTOUT): pro Slot exklusiv in einem der Buckets 0..2.
    // Der TransparentTri-Bucket ist ein PARALLELER Strom desselben Chunks und
    // wird von den Opaque-Loops bewusst nicht angefasst.
    if (req.vertices.empty()) {
        for (int k = 0; k < static_cast<int>(BucketKind::TransparentTri); ++k)
            releaseSlot(region, region.buckets[k], slot);
    } else {
        const BucketKind kind = kindForLod(req.lodLevel);
        const int ki = static_cast<int>(kind);
        // LOD-Wechsel über eine Bucket-Grenze (z. B. textured → flat): der alte
        // Eintrag im bisherigen Opaque-Bucket wird bei aktivem Cross-Fade NICHT
        // sofort freigegeben, sondern als Fade-OUT weitergezeichnet, bis der neue
        // LOD eingeblendet ist (advanceFades gibt ihn dann frei).
        // War der Chunk vor diesem Upload überhaupt sichtbar? Muss VOR den
        // Release-/Fade-Out-Schleifen stehen und über ALLE Opaque-Buckets laufen:
        // ein LOD-Wechsel wandert zwischen Buckets, ist aber kein Neu-Erscheinen.
        bool wasVisible = false;
        for (int k = 0; k < static_cast<int>(BucketKind::TransparentTri); ++k)
            if (region.buckets[k].slots[slot].live) { wasVisible = true; break; }

        bool haveFadeOut = false;
        for (int k = 0; k < static_cast<int>(BucketKind::TransparentTri); ++k) {
            if (k == ki) continue; // Wechsel INNERHALB desselben Buckets = kein Fade
            SlotAlloc& old = region.buckets[k].slots[slot];
            if (!old.live) continue;
            if (crossFade_ && fadeSeconds_ > 0.f && old.fadeDir >= 0) {
                old.fadeDir   = -1;               // alten LOD bis zum Ende stehen lassen
                old.fadeStart = glfwGetTime();
                haveFadeOut = true;
            } else {
                releaseSlot(region, region.buckets[k], slot); // Fade aus / stale ⇒ droppen
            }
        }
        // Ersetzung INNERHALB desselben Buckets (LOD 0↔1↔3, Fernband-Übernahme
        // im FlatTri-Bucket): die alte Allokation als Vorgänger aufheben, statt
        // sie in-place zu überschreiben — sonst gäbe es nichts, worüber der neue
        // Mesh einblenden könnte, und der Wechsel springt.
        SlotAlloc& target = region.buckets[ki].slots[slot];
        // NUR überblenden, wenn sich die QUELLE ändert: anderes LOD, oder die
        // Fernband-Heightmap weicht echten Voxeln. Ein Re-Mesh nach einem
        // Block-Edit trifft dieselbe Quelle bei gleichem LOD — dort muss der neue
        // Mesh sofort stehen, sonst bliebe der abgebaute Block noch das
        // Fade-Fenster lang als deckender Untergrund sichtbar.
        const bool sourceChanged = target.lodLevel != req.lodLevel ||
                                   target.farTile  != req.farTile;
        const bool sameBucketSwap = target.live && sourceChanged &&
                                    crossFade_ && fadeSeconds_ > 0.f &&
                                    kind != BucketKind::Points; // Points: kein EBO
        if (sameBucketSwap) {
            region.buckets[ki].outgoing.push_back(OutgoingSlot{
                target.verts, target.idx, target.usedVerts, target.usedIdx,
                slot, target.minY, target.maxY, glfwGetTime()});
            haveFadeOut = true;
        }
        uploadIntoSlot(region, region.buckets[ki], kind, slot,
                       req.vertices, req.morphY2, req.edgeMask, req.indices,
                       req.lodLevel, req.minY, req.maxY,
                       sameBucketSwap);
        // Nur einblenden, wenn ein Vorgänger darunter liegt (reiner Neu-Load ohne
        // Vorgänger läuft über appearStart, s. unten).
        SlotAlloc& neu = region.buckets[ki].slots[slot];
        neu.farTile = req.farTile;
        if (haveFadeOut) { neu.fadeDir = +1; neu.fadeStart = glfwGetTime(); }
        else             { neu.fadeDir = 0; }
        // Erstes Erscheinen ⇒ per Alpha einblenden statt aufzupoppen.
        neu.appearStart = (!wasVisible && appearSeconds_ > 0.f) ? glfwGetTime() : 0.0;
    }

    // ── Transparent-Strom (Pass T): paralleler Slot in Bucket 3. Leer = Release
    // (gleiche Semantik wie beim Opaque-Strom — Wasser abgebaut ⇒ Slot weg).
    if (req.verticesT.empty()) {
        releaseSlot(region, region.buckets[static_cast<int>(BucketKind::TransparentTri)], slot);
    } else {
        RegionBucket& tb = region.buckets[static_cast<int>(BucketKind::TransparentTri)];
        const bool tWasVisible = tb.slots[slot].live;
        uploadIntoSlot(region, tb, BucketKind::TransparentTri, slot,
                       req.verticesT, req.morphY2T, req.edgeMaskT, req.indicesT,
                       req.lodLevel, req.minYT, req.maxYT,
                       false);
        tb.slots[slot].appearStart =
            (!tWasVisible && appearSeconds_ > 0.f) ? glfwGetTime() : 0.0;
    }

    refreshRegionBounds(region);
}

void RegionMeshStore::advanceFades(double now) {
    // Pro Frame VOR dem Zeichnen: fertige Fade-OUTs freigeben, fertige Fade-INs
    // stabilisieren. Läuft auch bei crossFade_==false, damit in-flight-Fades beim
    // Ausschalten sauber auslaufen statt eingefroren stehen zu bleiben.
    const double dur = std::max(0.0001, static_cast<double>(fadeSeconds_));
    for (auto& [rk, region] : regions_) {
        (void)rk;
        bool changed = false;
        for (int k = 0; k < static_cast<int>(BucketKind::TransparentTri); ++k) {
            RegionBucket& b = region.buckets[k];
            if (b.liveCount == 0) continue;
            for (int s = 0; s < REGION_SLOT_COUNT; ++s) {
                SlotAlloc& sa = b.slots[s];
                if (!sa.live || sa.fadeDir == 0) continue;
                if ((now - sa.fadeStart) / dur >= 1.0) {
                    if (sa.fadeDir < 0) { releaseSlot(region, b, s); changed = true; }
                    else                { sa.fadeDir = 0; sa.fadeStart = 0.0; }
                }
            }
        }

        // Abgelaufene Vorgänger-Allokationen freigeben (Same-Bucket-Cross-Fade).
        for (RegionBucket& b : region.buckets) {
            for (auto it = b.outgoing.begin(); it != b.outgoing.end(); ) {
                if ((now - it->fadeStart) / dur < 1.0) { ++it; continue; }
                b.vertAlloc.release(it->verts);
                if (it->idx.count > 0) b.idxAlloc.release(it->idx);
                it = b.outgoing.erase(it);
                changed = true;
            }
        }

        // Einblend-Fenster (eigene Dauer, eigener Zähler) über ALLE Buckets —
        // auch den Transparent-Strom, der keinen LOD-Cross-Fade kennt. Fertige
        // Slots werden genullt und fallen damit in den Batch-Hotpath zurück.
        const double appearDur = std::max(0.0001, static_cast<double>(appearSeconds_));
        for (RegionBucket& b : region.buckets) {
            if (b.liveCount == 0) continue;
            for (int s = 0; s < REGION_SLOT_COUNT; ++s) {
                SlotAlloc& sa = b.slots[s];
                if (!sa.live || sa.appearStart <= 0.0) continue;
                if (now - sa.appearStart >= appearDur) sa.appearStart = 0.0;
            }
        }
        if (changed) refreshRegionBounds(region);
    }
}

void RegionMeshStore::uploadIntoSlot(Region& region, RegionBucket& b, BucketKind kind,
                                     int slot, const std::vector<uint32_t>& verts,
                                     const std::vector<uint16_t>& morphY2,
                                     const std::vector<uint8_t>& edgeMask,
                                     const std::vector<uint32_t>& indices,
                                     int lodLevel, int minY, int maxY, bool keepOld) {
    ensureBucketInit(b, kind);

    SlotAlloc& sa = b.slots[slot];
    const int nv = static_cast<int>(verts.size());
    const int ni = static_cast<int>(indices.size());

    // Fast-Path: neues Mesh passt in die vorhandenen (gepaddeten) Ranges →
    // in place per glBufferSubData ersetzen. Das ist der Einzelblock-Edit-Pfad.
    // keepOld verbietet ihn: die alte Range gehört jetzt einem OutgoingSlot und
    // wird noch gezeichnet — überschreiben würde den Cross-Fade-Untergrund
    // zerstören, freigeben ihn unter dem Zeichner wegziehen.
    const bool inPlace = !keepOld && sa.live && nv <= sa.verts.count && ni <= sa.idx.count;
    if (!inPlace) {
        if (sa.live && !keepOld) {
            b.vertAlloc.release(sa.verts);
            if (sa.idx.count > 0) b.idxAlloc.release(sa.idx);
        } else if (!sa.live) {
            ++b.liveCount;
            ++region.chunkCount;
        }
        const int padV = roundUpTo(nv, PAD_VERTS);
        int vFirst = b.vertAlloc.alloc(padV);
        if (vFirst < 0) {
            growBuffer(b, true, padV);
            vFirst = b.vertAlloc.alloc(padV);
        }
        sa.verts = {vFirst, padV};

        sa.idx = {0, 0};
        if (ni > 0) {
            const int padI = roundUpTo(ni, PAD_IDX);
            int iFirst = b.idxAlloc.alloc(padI);
            if (iFirst < 0) {
                growBuffer(b, false, padI);
                iFirst = b.idxAlloc.alloc(padI);
            }
            sa.idx = {iFirst, padI};
        }
    }

    subData(b.vboVerts, static_cast<size_t>(sa.verts.first) * sizeof(uint32_t),
            static_cast<size_t>(nv) * sizeof(uint32_t), verts.data());
    // Bits 0..5 = Slot (0..63), Bits 6..15 = LOD (0..1023). Per-Vertex-Werte
    // bleiben auch für Outgoing-Meshes gültig, wenn der Live-Slot schon wechselt.
    const uint16_t packedSlotLod = static_cast<uint16_t>((lodLevel << 6) | slot);
    slotLodScratch_.assign(static_cast<size_t>(nv), packedSlotLod);
    subData(b.vboSlots, static_cast<size_t>(sa.verts.first) * sizeof(uint16_t),
            static_cast<size_t>(nv) * sizeof(uint16_t), slotLodScratch_.data());
    static std::vector<uint16_t> noMorphScratch;
    const std::vector<uint16_t>* morph = &morphY2;
    if (morphY2.size() != verts.size()) {
        noMorphScratch.assign(static_cast<size_t>(nv), 0xFFFFu);
        morph = &noMorphScratch;
    }
    if (nv > 0)
        subData(b.vboMorphY2, static_cast<size_t>(sa.verts.first) * sizeof(uint16_t),
                static_cast<size_t>(nv) * sizeof(uint16_t), morph->data());
    // Kantenmaske: 0 ist der korrekte Ruhewert ("kein Rand"), der Fallback ist
    // also schlicht ein Null-Block - anders als beim Morph-Sentinel 0xFFFF.
    static std::vector<uint8_t> noEdgeScratch;
    const std::vector<uint8_t>* edges = &edgeMask;
    if (edgeMask.size() != verts.size()) {
        if (noEdgeScratch.size() < static_cast<size_t>(nv)) noEdgeScratch.assign(nv, 0u);
        edges = &noEdgeScratch;
    }
    if (nv > 0)
        subData(b.vboEdge, static_cast<size_t>(sa.verts.first) * sizeof(uint8_t),
                static_cast<size_t>(nv) * sizeof(uint8_t), edges->data());
    if (ni > 0)
        subData(b.ebo, static_cast<size_t>(sa.idx.first) * sizeof(uint32_t),
                static_cast<size_t>(ni) * sizeof(uint32_t), indices.data());

    sa.usedVerts = nv;
    sa.usedIdx   = ni;
    sa.lodLevel  = lodLevel;
    sa.minY      = minY;
    sa.maxY      = maxY;
    sa.live      = true;
}

void RegionMeshStore::processUploads(size_t maxBytes, int camCX, int camCZ) {
    if (!enabled_) return;

    // L1: Kopier-Buchhaltung pro Frame zurücksetzen. Growth/Compaction addieren
    // ihre glCopyBufferSubData-Bytes in frameCopyBytes_ und zählen so gegen das
    // Upload-Budget; frameGrowths_ deckelt Growths auf ≤1/Frame.
    frameCopyBytes_ = 0;
    frameGrowths_   = 0;

    // Gleiche Budget-Logik wie MeshLibrary::handleChunkMeshUploads: drainen,
    // Dedup per Chunk (neuestes gewinnt), nah vor fern, mindestens 1 pro Frame.
    {
        // Dedup per Hash statt linearer Suche. Vorher war das O(neu × pending):
        // beim Startladen stauen sich tausende Meshes in pending_, und JEDES neue
        // Ergebnis lief die ganze Liste ab — auf dem RENDER-Thread. Genau das
        // skalierte mit "viele Chunks gleichzeitig fertig" und ließ das Bild
        // hängen, obwohl gemesht längst auf den Workern wurde. Jetzt O(neu + pending).
        static std::vector<ChunkMeshUploadRequest> reqs;
        reqs.clear();
        uploadQueue_.drain_into(reqs);
        if (!reqs.empty()) {
            // regionTile getrennt halten: das Region-Tile ist am Eck-Chunk
            // (rx*8, rz*8) gekeyt und darf dessen Chunk-Upload nicht ersetzen.
            static std::unordered_map<int64_t, size_t> idx[2];
            idx[0].clear();
            idx[1].clear();
            for (size_t i = 0; i < pending_.size(); ++i)
                idx[pending_[i].regionTile ? 1 : 0]
                    [(static_cast<int64_t>(pending_[i].chunkX) << 32) |
                     static_cast<uint32_t>(pending_[i].chunkZ)] = i;

            for (auto& req : reqs) {
                auto& m = idx[req.regionTile ? 1 : 0];
                const int64_t k = (static_cast<int64_t>(req.chunkX) << 32) |
                                  static_cast<uint32_t>(req.chunkZ);
                auto it = m.find(k);
                if (it != m.end()) {
                    pending_[it->second] = std::move(req); // newest wins
                } else {
                    m.emplace(k, pending_.size());
                    pending_.push_back(std::move(req));
                }
            }
        }
    }

    // Zeitbudget: harte Obergrenze für das, was dieser Frame an GPU-Upload
    // erledigt. Bytes allein reichen nicht — s. setUploadMsBudget.
    const double tUploadStart = glfwGetTime();
    const double msBudget     = static_cast<double>(uploadMsBudget_);
    auto uploadMsSoFar = [&] { return (glfwGetTime() - tUploadStart) * 1000.0; };

    if (!pending_.empty()) {
        auto cheb = [camCX, camCZ](const ChunkMeshUploadRequest& r) {
            return std::max(std::abs(r.chunkX - camCX), std::abs(r.chunkZ - camCZ));
        };
        // Nur die vordersten Einträge müssen wirklich sortiert sein — pro Frame
        // wird ohnehin nur eine Handvoll hochgeladen (Zeitbudget). Ein voller
        // std::sort schaufelte bei tausenden Rückstau-Einträgen jeden Frame
        // zehntausende Move-Operationen über Structs mit je vier Vektoren.
        // nth_element bringt die K nächsten nach vorn (O(n)), sortiert werden
        // nur die. Die Reihenfolge dahinter ist egal: nächsten Frame neu.
        constexpr size_t kSortFront = 64;
        if (pending_.size() > kSortFront) {
            std::nth_element(pending_.begin(), pending_.begin() + kSortFront,
                             pending_.end(),
                             [&cheb](const ChunkMeshUploadRequest& a,
                                     const ChunkMeshUploadRequest& b) {
                                 return cheb(a) < cheb(b);
                             });
            std::sort(pending_.begin(), pending_.begin() + kSortFront,
                      [&cheb](const ChunkMeshUploadRequest& a,
                              const ChunkMeshUploadRequest& b) {
                          return cheb(a) < cheb(b);
                      });
        } else {
            std::sort(pending_.begin(), pending_.end(),
                      [&cheb](const ChunkMeshUploadRequest& a,
                              const ChunkMeshUploadRequest& b) {
                          return cheb(a) < cheb(b);
                      });
        }

        size_t bytesUploaded = 0;
        size_t done = 0;
        for (; done < pending_.size(); ++done) {
            // Budget = neue Mesh-Bytes + diesen Frame kopierte Growth-Bytes; nach
            // der ersten Growth Schluss (der auslösende Upload ist bereits erledigt),
            // der Rest wartet auf den nächsten Frame → kein Mehrfach-Growth-Spike.
            if (maxBytes > 0 && done > 0 &&
                (bytesUploaded + frameCopyBytes_ >= maxBytes || frameGrowths_ > 0)) break;
            // Mindestens EINER pro Frame (done > 0), sonst verhungert ein Mesh,
            // das allein schon über dem Budget liegt.
            if (msBudget > 0.0 && done > 0 && uploadMsSoFar() >= msBudget) break;
            auto& req = pending_[done];
            bytesUploaded += (req.vertices.size() + req.indices.size() +
                              req.verticesT.size() + req.indicesT.size()) * sizeof(uint32_t)
                           + (req.vertices.size() + req.verticesT.size()) *
                               (2 * sizeof(uint16_t) + sizeof(uint8_t));
            uploadOne(req);
        }
        pending_.erase(pending_.begin(), pending_.begin() + static_cast<std::ptrdiff_t>(done));
        if (done > 0)
            pendingCount_.fetch_sub(done, std::memory_order_relaxed);
    }

    // Zähler exakt nachziehen: Queue ist gedraint, pending_ ist die Wahrheit.
    // Heilt Drift durch Dedup-Drops (newest-wins ersetzt ohne Upload); zwischen
    // drain und store eingereihte Requests zählt der nächste Frame nach.
    pendingCount_.store(pending_.size(), std::memory_order_relaxed);

    // Compaction ist selbst eine Voll-Buffer-Kopie (plus Buffer-Neuanlage und
    // -Freigabe) — nicht im selben Frame wie eine Growth laufen lassen, und nur
    // wenn vom Zeitbudget noch etwas übrig ist.
    if (frameGrowths_ == 0 && (msBudget <= 0.0 || uploadMsSoFar() < msBudget))
        maybeCompactSome();

    drawstats::frameUploadMs += uploadMsSoFar();
}

void RegionMeshStore::compactBucket(RegionBucket& b) {
    // Laufende Cross-Fade-Vorgänger verwerfen: der Allocator wird unten komplett
    // neu aufgebaut und kennt nur Live-Slots — eine überlebende Outgoing-Range
    // zeigte danach in fremde Daten. Kostet höchstens EINEN ungefadeten Wechsel.
    releaseOutgoing(b);
    ++drawstats::windowCompactions;

    // Live-Ranges dicht in NEUE Buffer kopieren (verschiedene Buffer-Objekte →
    // keine Overlap-Beschränkung von glCopyBufferSubData). Kapazität schrumpft
    // auf ~125 % der Live-Daten.
    std::vector<int> order;
    order.reserve(REGION_SLOT_COUNT);
    int liveV = 0, liveI = 0;
    for (int s = 0; s < REGION_SLOT_COUNT; ++s) {
        if (!b.slots[s].live) continue;
        order.push_back(s);
        liveV += roundUpTo(std::max(b.slots[s].usedVerts, 1), PAD_VERTS);
        liveI += b.slots[s].idx.count > 0 ? roundUpTo(std::max(b.slots[s].usedIdx, 1), PAD_IDX) : 0;
    }
    std::sort(order.begin(), order.end(),
              [&b](int a, int c) { return b.slots[a].verts.first < b.slots[c].verts.first; });

    const int newVCap = std::max(roundUpTo(liveV + liveV / 4, PAD_VERTS), PAD_VERTS);
    const int newICap = liveI > 0 ? std::max(roundUpTo(liveI + liveI / 4, PAD_IDX), PAD_IDX) : b.idxAlloc.capacity;

    GLuint newVerts = makeBuffer(static_cast<size_t>(newVCap) * sizeof(uint32_t));
    GLuint newSlots = makeBuffer(static_cast<size_t>(newVCap) * sizeof(uint16_t));
    GLuint newMorph = makeBuffer(static_cast<size_t>(newVCap) * sizeof(uint16_t));
    GLuint newEdge  = makeBuffer(static_cast<size_t>(newVCap) * sizeof(uint8_t));
    GLuint newEbo   = b.ebo ? makeBuffer(static_cast<size_t>(newICap) * sizeof(uint32_t)) : 0;

    int vWrite = 0, iWrite = 0;
    for (int s : order) {
        SlotAlloc& sa = b.slots[s];
        const int padV = roundUpTo(std::max(sa.usedVerts, 1), PAD_VERTS);
        copyBuffer(b.vboVerts, newVerts,
                   static_cast<size_t>(sa.verts.first) * sizeof(uint32_t),
                   static_cast<size_t>(vWrite) * sizeof(uint32_t),
                   static_cast<size_t>(sa.usedVerts) * sizeof(uint32_t));
        copyBuffer(b.vboSlots, newSlots,
                   static_cast<size_t>(sa.verts.first) * sizeof(uint16_t),
                   static_cast<size_t>(vWrite) * sizeof(uint16_t),
                   static_cast<size_t>(sa.usedVerts) * sizeof(uint16_t));
        copyBuffer(b.vboMorphY2, newMorph,
                   static_cast<size_t>(sa.verts.first) * sizeof(uint16_t),
                   static_cast<size_t>(vWrite) * sizeof(uint16_t),
                   static_cast<size_t>(sa.usedVerts) * sizeof(uint16_t));
        copyBuffer(b.vboEdge, newEdge,
                   static_cast<size_t>(sa.verts.first) * sizeof(uint8_t),
                   static_cast<size_t>(vWrite) * sizeof(uint8_t),
                   static_cast<size_t>(sa.usedVerts) * sizeof(uint8_t));
        sa.verts = {vWrite, padV};
        vWrite += padV;

        if (sa.idx.count > 0) {
            const int padI = roundUpTo(std::max(sa.usedIdx, 1), PAD_IDX);
            copyBuffer(b.ebo, newEbo,
                       static_cast<size_t>(sa.idx.first) * sizeof(uint32_t),
                       static_cast<size_t>(iWrite) * sizeof(uint32_t),
                       static_cast<size_t>(sa.usedIdx) * sizeof(uint32_t));
            sa.idx = {iWrite, padI};
            iWrite += padI;
        }
    }

    glDeleteBuffers(1, &b.vboVerts);
    glDeleteBuffers(1, &b.vboSlots);
    glDeleteBuffers(1, &b.vboMorphY2);
    glDeleteBuffers(1, &b.vboEdge);
    if (b.ebo) glDeleteBuffers(1, &b.ebo);
    b.vboVerts = newVerts;
    b.vboSlots = newSlots;
    b.vboMorphY2 = newMorph;
    b.vboEdge  = newEdge;
    b.ebo      = newEbo;

    b.vertAlloc.reset(newVCap);
    if (vWrite > 0) b.vertAlloc.alloc(vWrite); // belegten Präfix reservieren
    b.idxAlloc.reset(b.ebo ? newICap : 0);
    if (iWrite > 0) b.idxAlloc.alloc(iWrite);

    rebuildVao(b); // Buffer-Namen haben gewechselt
}

void RegionMeshStore::maybeCompactSome() {
    // Round-Robin über die Regionen, wenige pro Frame prüfen, höchstens EINE
    // Bucket-Kompaktierung pro Frame (Spike-Vermeidung).
    if (regions_.empty()) return;
    size_t checked = 0;
    const size_t maxCheck = 8;
    auto it = regions_.begin();
    std::advance(it, static_cast<std::ptrdiff_t>(compactCursor_ % regions_.size()));
    while (checked < maxCheck && checked < regions_.size()) {
        for (RegionBucket& b : it->second.buckets) {
            // Same-Bucket-Cross-Fade-Vorgänger liegen außerhalb der Live-Slots.
            // Kompaktierung würde sie freigeben und mitten im Übergang entfernen.
            if (b.outgoing.empty() && b.vertAlloc.capacity >= COMPACT_MIN_CAP_ELEMS &&
                b.vertAlloc.freeTotal() > b.vertAlloc.capacity / 2) {
                compactBucket(b);
                compactCursor_ += checked + 1;
                return;
            }
        }
        ++checked;
        ++it;
        if (it == regions_.end()) it = regions_.begin();
    }
    compactCursor_ += checked;
}

// ─── Fern-Region-Pool (Phase 7 light) ────────────────────────────────────────

void RegionMeshStore::farPoolRebuildVao() {
    if (!farVao_) glGenVertexArrays(1, &farVao_);
    glBindVertexArray(farVao_);

    glBindBuffer(GL_ARRAY_BUFFER, farVboVerts_);
    glEnableVertexAttribArray(0);
    glVertexAttribIPointer(0, 1, GL_UNSIGNED_INT, sizeof(uint32_t), nullptr);

    if (farPoolMdi_) {
        // Per-Draw-Origin über den baseInstance-Trick: divisor 1, instanceCount=1
        // pro MDI-Command → Attribut-Fetch-Index = baseInstance. Float (kein I!).
        glBindBuffer(GL_ARRAY_BUFFER, farVboOrigins_);
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), nullptr);
        glVertexAttribDivisor(1, 1);
    } else {
        // Fallback: Origin kommt pro Draw als Current-Value (glVertexAttrib3f) —
        // Array aus, kein Instanz-Fetch, kein baseInstance (treiber-wasserdicht).
        glDisableVertexAttribArray(1);
    }

    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, farEbo_);
    glBindVertexArray(0);
}

void RegionMeshStore::farPoolInit() {
    if (farVboVerts_) return;
    // ~1275 Fern-Regionen bei rd=150 × ~300-800 Verts im Schnitt → 128k/192k
    // Startkapazität (~1,3 MB), Growth verdoppelt bei Bedarf.
    constexpr int V0 = 131072, I0 = 196608;
    farVboVerts_ = makeBuffer(static_cast<size_t>(V0) * sizeof(uint32_t));
    farEbo_      = makeBuffer(static_cast<size_t>(I0) * sizeof(uint32_t));
    farVertAlloc_.reset(V0);
    farIdxAlloc_.reset(I0);
    // Origins/Indirect: PERSISTENTE Buffer mit fester Startkapazität — die Daten
    // kommen pro Frame per glBufferSubData (farPoolStream), NICHT per Orphaning.
    glGenBuffers(1, &farVboOrigins_);
    glGenBuffers(1, &farIndirect_);
    farStreamCap_ = 4096; // Commands (~1,3k bei rd=150 → reichlich Reserve)
    glBindBuffer(GL_COPY_WRITE_BUFFER, farVboOrigins_);
    glBufferData(GL_COPY_WRITE_BUFFER,
                 static_cast<GLsizeiptr>(farStreamCap_) * 3 * sizeof(float),
                 nullptr, GL_DYNAMIC_DRAW);
    glBindBuffer(GL_COPY_WRITE_BUFFER, farIndirect_);
    glBufferData(GL_COPY_WRITE_BUFFER,
                 static_cast<GLsizeiptr>(farStreamCap_) * 5 * sizeof(uint32_t),
                 nullptr, GL_DYNAMIC_DRAW);
    farPoolRebuildVao();
}

void RegionMeshStore::farPoolGrow(bool vertexSide, int neededElems) {
    if (vertexSide) {
        const int oldCap = farVertAlloc_.capacity;
        const int newCap = std::max(oldCap * 2, oldCap + roundUpTo(neededElems, PAD_VERTS));
        GLuint newVerts = makeBuffer(static_cast<size_t>(newCap) * sizeof(uint32_t));
        copyBuffer(farVboVerts_, newVerts, 0, 0, static_cast<size_t>(oldCap) * sizeof(uint32_t));
        glDeleteBuffers(1, &farVboVerts_);
        farVboVerts_ = newVerts;
        farVertAlloc_.onGrown(newCap);
        frameCopyBytes_ += static_cast<size_t>(oldCap) * sizeof(uint32_t);
    } else {
        const int oldCap = farIdxAlloc_.capacity;
        const int newCap = std::max(oldCap * 2, oldCap + roundUpTo(neededElems, PAD_IDX));
        GLuint newEbo = makeBuffer(static_cast<size_t>(newCap) * sizeof(uint32_t));
        copyBuffer(farEbo_, newEbo, 0, 0, static_cast<size_t>(oldCap) * sizeof(uint32_t));
        glDeleteBuffers(1, &farEbo_);
        farEbo_ = newEbo;
        farIdxAlloc_.onGrown(newCap);
        frameCopyBytes_ += static_cast<size_t>(oldCap) * sizeof(uint32_t);
    }
    ++frameGrowths_;
    farPoolRebuildVao(); // Buffer-Namen haben gewechselt
}

void RegionMeshStore::farPoolUpload(const ChunkMeshUploadRequest& req) {
    farPoolInit();
    FarPoolEntry& e = farEntries_[regionKeyFor(req.chunkX, req.chunkZ)];
    e.regionX = req.chunkX >> 3;
    e.regionZ = req.chunkZ >> 3;

    const int nv = static_cast<int>(req.vertices.size());
    const int ni = static_cast<int>(req.indices.size());

    // In-Place-Fastpath wie uploadOne: Re-Mesh ähnlicher Größe bleibt in seiner Range.
    const bool inPlace = e.live && nv <= e.verts.count && ni <= e.idx.count;
    if (!inPlace) {
        if (e.live) {
            farVertAlloc_.release(e.verts);
            farIdxAlloc_.release(e.idx);
        }
        const int padV = roundUpTo(nv, PAD_VERTS);
        int vFirst = farVertAlloc_.alloc(padV);
        if (vFirst < 0) {
            farPoolGrow(true, padV);
            vFirst = farVertAlloc_.alloc(padV);
        }
        e.verts = {vFirst, padV};

        const int padI = roundUpTo(ni, PAD_IDX);
        int iFirst = farIdxAlloc_.alloc(padI);
        if (iFirst < 0) {
            farPoolGrow(false, padI);
            iFirst = farIdxAlloc_.alloc(padI);
        }
        e.idx = {iFirst, padI};
    }

    subData(farVboVerts_, static_cast<size_t>(e.verts.first) * sizeof(uint32_t),
            static_cast<size_t>(nv) * sizeof(uint32_t), req.vertices.data());
    subData(farEbo_, static_cast<size_t>(e.idx.first) * sizeof(uint32_t),
            static_cast<size_t>(ni) * sizeof(uint32_t), req.indices.data());

    e.usedVerts = nv;
    e.usedIdx   = ni;
    e.minY      = req.minY;
    e.maxY      = req.maxY;
    e.live      = true;
}

void RegionMeshStore::farPoolRelease(int64_t regionKey) {
    auto it = farEntries_.find(regionKey);
    if (it == farEntries_.end()) return;
    if (it->second.live) {
        farVertAlloc_.release(it->second.verts);
        farIdxAlloc_.release(it->second.idx);
    }
    farEntries_.erase(it);
}

void RegionMeshStore::farPoolBind() {
    glBindVertexArray(farVao_);
    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, farIndirect_);
}

void RegionMeshStore::farPoolStream(const void* origins, const void* cmds, int count) {
    // Persistente Buffer + SubData statt per-Frame-Orphaning: glBufferData jeden
    // Frame auf einem VAO-gebundenen Attribut-Buffer provozierte Treiber-Races
    // (Commands/Origins einen Frame versetzt → Fern-Tiles an falschen Positionen
    // = Flackern im Fernband). SubData ist GL-seitig synchronisiert; bei ~26 KB
    // pro Frame ist ein etwaiger Sync trivial.
    constexpr size_t kOriginBytes = 3 * sizeof(float);    // vec3
    constexpr size_t kCmdBytes    = 5 * sizeof(uint32_t); // DrawElementsIndirectCommand
    if (count > farStreamCap_) {
        while (farStreamCap_ < count) farStreamCap_ *= 2;
        // Buffer-NAMEN bleiben gleich → VAO-Attribut-Bindung bleibt gültig.
        glBindBuffer(GL_COPY_WRITE_BUFFER, farVboOrigins_);
        glBufferData(GL_COPY_WRITE_BUFFER,
                     static_cast<GLsizeiptr>(farStreamCap_) * static_cast<GLsizeiptr>(kOriginBytes),
                     nullptr, GL_DYNAMIC_DRAW);
        glBindBuffer(GL_COPY_WRITE_BUFFER, farIndirect_);
        glBufferData(GL_COPY_WRITE_BUFFER,
                     static_cast<GLsizeiptr>(farStreamCap_) * static_cast<GLsizeiptr>(kCmdBytes),
                     nullptr, GL_DYNAMIC_DRAW);
    }
    subData(farVboOrigins_, 0, static_cast<size_t>(count) * kOriginBytes, origins);
    subData(farIndirect_, 0, static_cast<size_t>(count) * kCmdBytes, cmds);
}

void RegionMeshStore::destroyBucketGL(RegionBucket& b) {
    if (b.vao)      glDeleteVertexArrays(1, &b.vao);
    if (b.vboVerts) glDeleteBuffers(1, &b.vboVerts);
    if (b.vboSlots) glDeleteBuffers(1, &b.vboSlots);
    if (b.vboMorphY2) glDeleteBuffers(1, &b.vboMorphY2);
    if (b.vboEdge)    glDeleteBuffers(1, &b.vboEdge);
    if (b.ebo)      glDeleteBuffers(1, &b.ebo);
    b = RegionBucket{};
}

void RegionMeshStore::releaseChunk(int cx, int cz) {
    auto it = regions_.find(regionKeyFor(cx, cz));
    if (it == regions_.end()) return;
    Region& region = it->second;
    const int slot = slotFor(cx, cz);
    for (RegionBucket& b : region.buckets) releaseSlot(region, b, slot);
    if (region.chunkCount <= 0) {
        releaseRegion(it->first);
    } else {
        refreshRegionBounds(region);
    }
}

void RegionMeshStore::releaseRegion(int64_t regionKey) {
    auto it = regions_.find(regionKey);
    if (it == regions_.end()) return;
    for (RegionBucket& b : it->second.buckets) destroyBucketGL(b);
    if (it->second.query) glDeleteQueries(1, &it->second.query);
    regions_.erase(it);
}

size_t RegionMeshStore::gpuBytes() {
    size_t total = 0;
    for (const auto& [k, region] : regions_)
        for (const RegionBucket& b : region.buckets)
            total += static_cast<size_t>(b.vertAlloc.capacity) *
                         (sizeof(uint32_t) + 2 * sizeof(uint16_t) + sizeof(uint8_t))
                   + static_cast<size_t>(b.idxAlloc.capacity) * sizeof(uint32_t);
    // Fern-Region-Pool (Origins/Indirect sind transiente Stream-Buffer, ~KB).
    total += static_cast<size_t>(farVertAlloc_.capacity) * sizeof(uint32_t)
           + static_cast<size_t>(farIdxAlloc_.capacity) * sizeof(uint32_t);
    return total;
}

} // namespace render
