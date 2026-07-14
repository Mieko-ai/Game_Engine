#include "ChunkManager.h"
#include "ChunkMeshData.h"
#include "Resources/MeshLibrary.h"
#include "Resources/ShaderLibary.h"
#include "Resources/TextureManager.h"
#include "core/Camera.h"
#include "Render/Window.h"
#include "render/RenderRebase.h"
#include "render/DrawStats.h"
#include "render/RegionMeshStore.h"
#include <glad/glad.h>
#include <string>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <vector>

// EXT_texture_filter_anisotropic — glad exposes neither enum; values are universal.
#ifndef GL_TEXTURE_MAX_ANISOTROPY
#define GL_TEXTURE_MAX_ANISOTROPY     0x84FE
#define GL_MAX_TEXTURE_MAX_ANISOTROPY 0x84FF
#endif

namespace {
// Six frustum planes (Gribb–Hartmann) extracted from a view-projection matrix,
// stored as vec4(a,b,c,d) with the plane equation a*x+b*y+c*z+d = 0 and the
// normal pointing into the frustum. Used for per-chunk AABB culling.
struct Frustum {
    glm::vec4 planes[6];
};

Frustum extractFrustum(const glm::mat4& m) {
    Frustum f{};
    // rows of m (glm is column-major: m[col][row])
    const glm::vec4 r0(m[0][0], m[1][0], m[2][0], m[3][0]);
    const glm::vec4 r1(m[0][1], m[1][1], m[2][1], m[3][1]);
    const glm::vec4 r2(m[0][2], m[1][2], m[2][2], m[3][2]);
    const glm::vec4 r3(m[0][3], m[1][3], m[2][3], m[3][3]);
    f.planes[0] = r3 + r0; // left
    f.planes[1] = r3 - r0; // right
    f.planes[2] = r3 + r1; // bottom
    f.planes[3] = r3 - r1; // top
    f.planes[4] = r3 + r2; // near
    f.planes[5] = r3 - r2; // far
    for (auto& p : f.planes) {
        float len = glm::length(glm::vec3(p));
        if (len > 0.0f) p /= len;
    }
    return f;
}

// True if the AABB [mn, mx] is at least partially inside the frustum.
// Marge: der Kamera-Cull-Snapshot kann dem Render-Frame einen Update-Tick
// hinterherlaufen — 16 Blöcke (1 Chunk) Toleranz maskieren die Restlatenz
// (kein Pop-in am Bildrand beim Schwenken). Ebenen sind normalisiert (s. o.),
// die Marge ist also eine echte Weltdistanz. Kosten: schmaler Ring mehr subDraws.
bool aabbInFrustum(const Frustum& f, const glm::vec3& mn, const glm::vec3& mx) {
    constexpr float kFrustumMarginBlocks = 16.0f;
    for (const glm::vec4& p : f.planes) {
        // Positive vertex: the AABB corner furthest along the plane normal.
        glm::vec3 pv(p.x >= 0 ? mx.x : mn.x,
                     p.y >= 0 ? mx.y : mn.y,
                     p.z >= 0 ? mx.z : mn.z);
        if (glm::dot(glm::vec3(p), pv) + p.w < -kFrustumMarginBlocks)
            return false; // fully outside this plane (inkl. Marge)
    }
    return true;
}

// ---------------------------------------------------------------------------
// Hardware occlusion culling (render thread only).
//
// Per chunk we keep one occlusion query and its last visibility result. Each frame
// runs two passes: (A) draw the chunks that were visible last frame (front-to-back,
// so nearer chunks fill the depth buffer first), then (B) re-test every candidate's
// bounding box with an occlusion query against that depth buffer, colour/depth
// writes disabled. Results are read back on the NEXT frame (1-frame latency) to
// avoid GPU stalls. New chunks default to visible → no first-frame pop-in.
// ---------------------------------------------------------------------------
struct OcclState {
    GLuint   query    = 0;
    bool     visible  = true;  // result of the last resolved query (drawn this frame?)
    bool     pending  = false; // a query was issued and not yet read back
    unsigned lastSeen = 0;     // frame index this chunk was last a frustum candidate
};

struct OcclusionGL {
    GLuint program = 0, vao = 0, vbo = 0, ebo = 0;
    GLint  uViewProj = -1, uBoxMin = -1, uBoxMax = -1;
    bool   ready = false;
};

GLuint compileOcclShader(GLenum type, const char* src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    return s;
}

// Lazily build the unit-cube program + VAO used to rasterise chunk AABBs.
// Cube corners are 0/1; the shader lerps them between uBoxMin/uBoxMax.
OcclusionGL& occlusionGL() {
    static OcclusionGL o;
    if (o.ready) return o;

    const char* vs =
        "#version 330 core\n"
        "layout(location=0) in vec3 aCorner;\n"
        "uniform mat4 uViewProj; uniform vec3 uBoxMin; uniform vec3 uBoxMax;\n"
        "void main(){ vec3 p = mix(uBoxMin, uBoxMax, aCorner);\n"
        "             gl_Position = uViewProj * vec4(p, 1.0); }\n";
    const char* fs =
        "#version 330 core\n"
        "void main(){}\n";

    GLuint v = compileOcclShader(GL_VERTEX_SHADER, vs);
    GLuint f = compileOcclShader(GL_FRAGMENT_SHADER, fs);
    o.program = glCreateProgram();
    glAttachShader(o.program, v);
    glAttachShader(o.program, f);
    glLinkProgram(o.program);
    glDeleteShader(v);
    glDeleteShader(f);
    o.uViewProj = glGetUniformLocation(o.program, "uViewProj");
    o.uBoxMin   = glGetUniformLocation(o.program, "uBoxMin");
    o.uBoxMax   = glGetUniformLocation(o.program, "uBoxMax");

    static const float corners[24] = {
        0,0,0,  1,0,0,  1,1,0,  0,1,0,
        0,0,1,  1,0,1,  1,1,1,  0,1,1
    };
    static const unsigned idx[36] = {
        0,1,2, 0,2,3,   4,6,5, 4,7,6,   0,3,7, 0,7,4,
        1,5,6, 1,6,2,   0,4,5, 0,5,1,   3,2,6, 3,6,7
    };
    glGenVertexArrays(1, &o.vao);
    glBindVertexArray(o.vao);
    glGenBuffers(1, &o.vbo);
    glBindBuffer(GL_ARRAY_BUFFER, o.vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(corners), corners, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), (void*)0);
    glGenBuffers(1, &o.ebo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, o.ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(idx), idx, GL_STATIC_DRAW);
    glBindVertexArray(0);

    o.ready = true;
    return o;
}

// Dedicated sampler for the chunk passes: trilinear mipmaps + LINEAR + anisotropy +
// REPEAT (per-block tiling). Fixes distant texture shimmer; isolated via a sampler
// object so entity/video textures keep their own filtering.
GLuint chunkSampler() {
    static GLuint sampler = 0;
    if (!sampler) {
        glGenSamplers(1, &sampler);
        glSamplerParameteri(sampler, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glSamplerParameteri(sampler, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glSamplerParameteri(sampler, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glSamplerParameteri(sampler, GL_TEXTURE_WRAP_T, GL_REPEAT);
        GLfloat maxAniso = 1.0f;
        glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY, &maxAniso);
        glSamplerParameterf(sampler, GL_TEXTURE_MAX_ANISOTROPY, std::min(maxAniso, 8.0f));
    }
    return sampler;
}

// 16×64-Block-Palette als 1024×1-RGBA-Textur (Unit 1): Index = (renderLayer<<6)
// | texId. Ersetzt das uBlockColors[64]-Uniform-Array — pro Render-Layer eine
// eigene 64er-Bank (bis 1024 Flat-Looks, keine texId-Kollisionen mehr); Alpha
// trägt die Deckkraft für den TRANSPARENT-Pass. Rebuild nur bei neuen Blöcken.
GLuint blockPaletteTex(const BlockLib& blockLib) {
    static GLuint tex = 0;
    static int builtCount = -1;
    const int count = blockLib.blockCount();
    if (tex && builtCount == count) return tex;
    builtCount = count;

    static std::array<uint8_t, 1024 * 4> px;
    px.fill(0);
    for (int id = 1; id < count; ++id) {
        const BlockDef& def = blockLib.getBlockDef(id);
        for (int f = 0; f < 6; ++f) {
            const int idx = ((def.renderLayer & 0xF) << 6) | (def.textureID[f] & 0x3F);
            px[static_cast<size_t>(idx) * 4 + 0] = static_cast<uint8_t>(def.color[0] * 255.0f);
            px[static_cast<size_t>(idx) * 4 + 1] = static_cast<uint8_t>(def.color[1] * 255.0f);
            px[static_cast<size_t>(idx) * 4 + 2] = static_cast<uint8_t>(def.color[2] * 255.0f);
            px[static_cast<size_t>(idx) * 4 + 3] = static_cast<uint8_t>(def.alpha    * 255.0f);
        }
    }
    if (!tex) glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1024, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);
    return tex;
}
} // namespace

Chunk* ChunkManager::getChunk(int cx, int cz) {
    auto it = chunks_.find(key(cx, cz));
    return it != chunks_.end() ? it->second.get() : nullptr;
}

NeighborMasks ChunkManager::gatherNeighborMasks(int cx, int cz) {
    NeighborMasks m;
    const int CS = CHUNK_SIZE, CH = CHUNK_HEIGHT;
    if (Chunk* n = getChunk(cx + 1, cz)) {
        m.pX.resize(CH * CS);
        for (int y = 0; y < CH; ++y)
            for (int z = 0; z < CS; ++z)
                m.pX[y * CS + z] = n->getBlock(0, y, z) != 0;
    }
    if (Chunk* n = getChunk(cx - 1, cz)) {
        m.nX.resize(CH * CS);
        for (int y = 0; y < CH; ++y)
            for (int z = 0; z < CS; ++z)
                m.nX[y * CS + z] = n->getBlock(CS - 1, y, z) != 0;
    }
    if (Chunk* n = getChunk(cx, cz + 1)) {
        m.pZ.resize(CH * CS);
        for (int y = 0; y < CH; ++y)
            for (int x = 0; x < CS; ++x)
                m.pZ[y * CS + x] = n->getBlock(x, y, 0) != 0;
    }
    if (Chunk* n = getChunk(cx, cz - 1)) {
        m.nZ.resize(CH * CS);
        for (int y = 0; y < CH; ++y)
            for (int x = 0; x < CS; ++x)
                m.nZ[y * CS + x] = n->getBlock(x, y, CS - 1) != 0;
    }
    return m;
}

void ChunkManager::markNeighborsDirty(int cx, int cz) {
    if (Chunk* n = getChunk(cx + 1, cz)) n->markDirty();
    if (Chunk* n = getChunk(cx - 1, cz)) n->markDirty();
    if (Chunk* n = getChunk(cx, cz + 1)) n->markDirty();
    if (Chunk* n = getChunk(cx, cz - 1)) n->markDirty();
}

bool ChunkManager::requestMeshRebuild(int cx, int cz, int lod, bool highPriority) {
    int64_t k = key(cx, cz);
    Chunk* chunk = getChunk(cx, cz);
    if (!chunk) return false;
    if (inFlight_.count(k)) return false;

    LoadRequest req;
    req.chunkRequest = ChunkLoadRequest{
        cx, cz, lod, highPriority,
        chunk->blocks
    };
    req.chunkRequest->neighbors = gatherNeighborMasks(cx, cz);
    if (Loaderloop::enqueue_request(req)) {
        inFlight_.insert(k);
        chunk->clearDirty(); // dirty consumed at enqueue; commit only clears inFlight
        return true;
    }
    return false;
}

// Worker-Generierung (Density-Pyramide): leichter Request ohne Fill auf dem
// Update-Thread — der Loader-Worker füllt selbst aus der Dichtefunktion
// (densityFillBlocks) und mesht; commitChunkResults übernimmt die Blöcke.
// highPriority: Nahband-Terrain ist sofort sichtbar und überholt die teuren
// Fern-Region-Builds (~150k Dichte-Evals) in der Worker-Queue.
bool ChunkManager::requestChunkGenerate(int cx, int cz, int lod, int lattice) {
    int64_t k = key(cx, cz);
    if (inFlight_.count(k)) return false;
    // Billiger Vorab-Check, bevor Nachbar-Masken gebaut werden (Cap voll ⇒
    // der Enqueue schlüge ohnehin fehl).
    if (!Loaderloop::can_accept_request()) return false;

    const bool existed = chunks_.count(k) != 0;
    if (!existed)
        chunks_[k] = std::make_unique<Chunk>(cx, cz);

    LoadRequest req;
    ChunkLoadRequest cr;
    cr.chunkX       = cx;
    cr.chunkZ       = cz;
    cr.lodLevel     = lod;
    cr.highPriority = true;
    cr.generate     = true;
    cr.genLattice   = lattice;
    cr.neighbors    = gatherNeighborMasks(cx, cz);
    req.chunkRequest = std::move(cr);
    // KEIN markNeighborsDirty hier — die Blöcke sind noch Luft; das Re-Cullen
    // der Nachbarn passiert beim Commit, wenn die echten Blöcke da sind.
    if (!Loaderloop::enqueue_request(req)) {
        // Cap zwischenzeitlich voll: frisch angelegten Luft-Chunk wieder
        // entfernen, sonst gälte er als „präsent" und würde nie generiert
        // (streamAroundGenerate dedupt über chunks_ → Dauerloch).
        if (!existed) chunks_.erase(k);
        return false;
    }
    inFlight_.insert(k);
    chunks_[k]->clearDirty();
    return true;
}

// Ring-Streaming wie streamAround, aber über Generate-Requests (Worker-Fill).
// Bricht beim ersten Enqueue-Fehlschlag ab: der ist nur mit vollem Loader-Cap
// möglich (Dedup läuft vorher über chunks_), weiterscannen wäre vergebens.
int ChunkManager::streamAroundGenerate(int camCX, int camCZ, int radius,
                                       int maxNewPerCall, int lattice) {
    int created = 0;
    for (int r = 0; r <= radius && created < maxNewPerCall; ++r) {
        for (int dz = -r; dz <= r && created < maxNewPerCall; ++dz) {
            for (int dx = -r; dx <= r && created < maxNewPerCall; ++dx) {
                if (std::max(std::abs(dx), std::abs(dz)) != r) continue; // nur Ring r
                int cx = camCX + dx, cz = camCZ + dz;
                if (chunks_.count(key(cx, cz))) continue; // geladen/angefordert
                if (!requestChunkGenerate(cx, cz, desiredLodForDistance(r), lattice))
                    return created;
                ++created;
            }
        }
    }
    return created;
}

void ChunkManager::commitChunkResults(std::vector<LoadResult>& results) {
    for (auto& data : results) {
        if (!data.chunkResult.has_value()) continue;
        ChunkMeshResult& res = *data.chunkResult; // non-const: genBlocks wird gemoved
        if (!res.valid) continue;

        int64_t k = key(res.chunkX, res.chunkZ);

        if (res.regionTile) {
            // Fern-Region-Ergebnis (Phase 3): nur einspielen, wenn die Region noch
            // region-owned ist — ein spätes Tile darf frische Chunk-Tiles nie
            // überschreiben (D3). Existiert nur im RegionMeshStore-Pfad (D6).
            auto it = farRegionState_.find(key(res.chunkX >> 3, res.chunkZ >> 3));
            if (it == farRegionState_.end()) continue;
            it->second.inFlight = false;
            if (it->second.takeover) continue;
            if (!render::RegionMeshStore::enabled()) continue;
        } else if (res.farTile) {
            // Fernband-Ergebnis: nur einspielen, wenn das Tile noch fern-owned ist.
            auto it = farState_.find(k);
            if (it == farState_.end()) continue; // inzwischen entladen → verwerfen
            it->second.inFlight = false;
            it->second.lod      = static_cast<int8_t>(res.lodLevel);
            if (chunks_.count(k)) continue;      // Nahband besitzt den Slot inzwischen
        } else {
            // Vor dem Empty-Check: auch ein leeres Ergebnis beendet den Flug — sonst
            // bleibt der Chunk für immer als in-flight markiert (Leak, kein Re-Mesh mehr).
            inFlight_.erase(k);

            Chunk* chunk = getChunk(res.chunkX, res.chunkZ);
            if (!chunk) continue; // während des Builds entladen → Ergebnis verwerfen
            if (!res.genBlocks.empty()) {
                // Worker-generierte Blöcke übernehmen (friend-Zugriff). Nachbarn
                // erst JETZT re-cullen — bis hierhin war der Chunk Luft, ein
                // früheres markNeighborsDirty hätte gegen Luft geculled.
                chunk->blocks = std::move(res.genBlocks);
                markNeighborsDirty(res.chunkX, res.chunkZ);
            }
            chunk->uploadedLod = res.lodLevel;
            // Do NOT clearDirty() here: dirty is cleared at enqueue time. A chunk
            // marked dirty by a neighbour while in-flight must stay dirty to re-mesh.
        }

        // Leere Meshes (Luft-Chunk): der RegionMeshStore nutzt sie als Slot-Release;
        // der Legacy-Pfad kann sie nicht darstellen → dort weiterhin skippen.
        if (res.meshData.empty() && !render::RegionMeshStore::enabled()) continue;

        ChunkMeshUploadRequest upload{
            res.chunkX, res.chunkZ, res.lodLevel,
            res.meshData.minY, res.meshData.maxY,
            res.meshData.vertices,
            res.meshData.indices
        };
        upload.verticesT  = res.meshData.verticesT; // Transparent-Strom (Pass T)
        upload.indicesT   = res.meshData.indicesT;
        upload.minYT      = res.meshData.minYT;
        upload.maxYT      = res.meshData.maxYT;
        upload.regionTile = res.regionTile;
        if (render::RegionMeshStore::enabled())
            render::RegionMeshStore::enqueue(std::move(upload));
        else
            MeshLibrary::enqueueChunkMeshUpload(std::move(upload));
    }
}

bool ChunkManager::enqueueFarRequest(int cx, int cz, int lod) {
    // Fern = niedrige Priorität: nur annehmen, solange die Nahband-Hälfte der
    // Loader-Kapazität frei bleibt (sonst nächsten Tick erneut versuchen).
    if (!Loaderloop::hasLowPrioCapacity()) return false;
    LoadRequest req;
    req.chunkRequest = ChunkLoadRequest{cx, cz, lod, false, {}, {}, true};
    return Loaderloop::enqueue_request(req);
}

int ChunkManager::desiredFarLodForDistance(int dist, int fullRadius) const {
    // Basis = LOD des äußersten Nahrings → die Bandgrenze ist nahtlos, weil beide
    // Seiten dieselbe Zellgröße meshen (buildMerged vs. buildFar, gleiche Semantik).
    const int base = std::clamp(desiredLodForDistance(fullRadius), 4, 7);
    return dist <= fullRadius + 24 ? base : 7; // ganz weit draußen: 1 Zelle/Chunk
}

int ChunkManager::streamFarAround(int camCX, int camCZ, int fullRadius, int farRadius,
                                  int maxNewPerCall) {
    // Kamera-Chunk gewechselt → Scan von der Bandinnenkante neu beginnen.
    if (camCX != farScanCamCX_ || camCZ != farScanCamCZ_) {
        farScanCamCX_ = camCX;
        farScanCamCZ_ = camCZ;
        farScanRing_  = fullRadius + 1;
    }

    // Phase 3: Chunk-Tile-Zone endet region-aligned vor der Region-Tile-Zone.
    // (Ring-Cap allein reicht nicht — je nach Kameraposition innerhalb ihrer Region
    // können Chunks am Zonenrand trotzdem in einer dR>=innerR-Region liegen →
    // zusätzlicher per-Tile-Check unten.)
    const int innerRegionR = farRegionInnerRadius(fullRadius);
    const int scanMax = regionFarActive_
        ? std::min(farRadius, (innerRegionR - 1) * 8 + 7) // äußerster Chunk der letzten chunk-granularen Region-Schale
        : farRadius;

    int created = 0;
    bool outOfCapacity = false;
    int ringsScanned = 0;
    constexpr int maxRingsPerCall = 24;

    while (farScanRing_ <= scanMax && ringsScanned < maxRingsPerCall &&
           created < maxNewPerCall && !outOfCapacity) {
        const int r = farScanRing_;
        const int lod = desiredFarLodForDistance(r, fullRadius);

        auto tryTile = [&](int cx, int cz) {
            if (created >= maxNewPerCall || outOfCapacity) return;
            if (regionFarActive_) {
                const int dR = std::max(std::abs((cx >> 3) - (camCX >> 3)),
                                        std::abs((cz >> 3) - (camCZ >> 3)));
                if (dR >= innerRegionR) return; // Region-Tile-Zone (Phase 3)
            }
            const int64_t k = key(cx, cz);
            if (chunks_.count(k) || farState_.count(k)) return; // nah-owned oder vorhanden
            if (enqueueFarRequest(cx, cz, lod)) {
                farState_[k] = FarTile{static_cast<int8_t>(lod), true, static_cast<int16_t>(r)};
                ++created;
                // Übernahme-Härtung: ab dem ERSTEN Chunk-Tile der Region späte
                // Region-Tiles im Commit droppen — das takeover-Flag aus
                // updateFarRegions käme bis zu 4 Ticks später (Wettlauf-Fenster,
                // in dem ein Region-Tile-Upload frische Chunk-Tiles wegwischte).
                if (regionFarActive_) {
                    auto rit = farRegionState_.find(key(cx >> 3, cz >> 3));
                    if (rit != farRegionState_.end()) rit->second.takeover = true;
                }
            } else {
                outOfCapacity = true; // Loader voll → Abbruch, Ring bleibt stehen
            }
        };

        // Chebyshev-Ring r: obere/untere Kante inkl. Ecken, dann linke/rechte Kante.
        for (int dx = -r; dx <= r; ++dx) { tryTile(camCX + dx, camCZ - r); tryTile(camCX + dx, camCZ + r); }
        for (int dz = -r + 1; dz <= r - 1; ++dz) { tryTile(camCX - r, camCZ + dz); tryTile(camCX + r, camCZ + dz); }

        // Ring nur weiterschalten, wenn er vollständig durchlaufen wurde: bei
        // Budget-/Kapazitätsabbruch wird er nächsten Tick idempotent nachgeholt
        // (vorhandene farState_-Einträge werden übersprungen — billig).
        if (created >= maxNewPerCall || outOfCapacity) break;
        ++farScanRing_;
        ++ringsScanned;
    }

    statFarTiles_.store(static_cast<int>(farState_.size()), std::memory_order_relaxed);
    return created;
}

void ChunkManager::updateFarTiles(int camCX, int camCZ, int fullRadius, int farRadius, int budget) {
    const int innerRegionR = farRegionInnerRadius(fullRadius);
    for (auto it = farState_.begin(); it != farState_.end(); ) {
        const int cx = static_cast<int>(it->first >> 32);
        const int cz = static_cast<int>(static_cast<int32_t>(it->first & 0xFFFFFFFFll));
        const int dist = std::max(std::abs(cx - camCX), std::abs(cz - camCZ));

        // Vom Nahband übernommen ODER hinter der Release-Marge (rd+2, ausgerichtet
        // auf die Region-Freigabe in drawChunksRegions) → Eintrag entfernen.
        if (chunks_.count(it->first) || dist > farRadius + 2) {
            it = farState_.erase(it);
            continue;
        }

        // Phase 3: Zone gehört jetzt den Region-Tiles → SOFORT weg, ohne Marge (D4).
        // Eine Marge erzeugte Zombie-State (Eintrag lebt, Slot vom Region-Tile-Upload
        // gewiped → unsichtbare Chunks beim Wiedereintritt). Re-Entry ist sicher:
        // der Ring-Cursor resettet bei jedem Kamera-Chunk-Wechsel.
        if (regionFarActive_) {
            const int dR = std::max(std::abs((cx >> 3) - (camCX >> 3)),
                                    std::abs((cz >> 3) - (camCZ >> 3)));
            if (dR >= innerRegionR) {
                it = farState_.erase(it);
                continue;
            }
        }

        FarTile& ft = it->second;
        if (!ft.inFlight && budget > 0) {
            const int want = desiredFarLodForDistance(dist, fullRadius);
            if (want != ft.lod && (ft.anchorDist < 0 || std::abs(dist - ft.anchorDist) >= 2)) {
                if (enqueueFarRequest(cx, cz, want)) {
                    ft.inFlight   = true;
                    ft.lod        = static_cast<int8_t>(want);
                    ft.anchorDist = static_cast<int16_t>(dist);
                    --budget;
                }
            }
        }
        ++it;
    }
    statNearChunks_.store(static_cast<int>(chunks_.size()), std::memory_order_relaxed);
    statFarTiles_.store(static_cast<int>(farState_.size()), std::memory_order_relaxed);
}

bool ChunkManager::enqueueFarRegionRequest(int rx, int rz) {
    // Wie enqueueFarRequest: niedrige Priorität, Nahband darf nie verhungern.
    if (!Loaderloop::hasLowPrioCapacity()) return false;
    LoadRequest req;
    ChunkLoadRequest cr;
    cr.chunkX     = rx * 8; // Region-Eck-Chunk (D1): regionKeyFor/Distanz-Sort laufen unverändert
    cr.chunkZ     = rz * 8;
    cr.lodLevel   = 7;
    cr.regionTile = true;
    req.chunkRequest = std::move(cr);
    return Loaderloop::enqueue_request(req);
}

int ChunkManager::streamFarRegionsAround(int camCX, int camCZ, int fullRadius,
                                         int renderDistance, int maxNewPerCall) {
    // Spiegel von streamFarAround, aber in REGION-Koordinaten: Ringe sind 8× kürzer,
    // der Cursor resettet bei Kamera-REGION-Wechsel (nicht pro Chunk — sonst würde
    // der Scan beim Durchfliegen einer Region 8× neu starten).
    const int camRX = camCX >> 3, camRZ = camCZ >> 3;
    const int innerR = farRegionInnerRadius(fullRadius);
    const int outerR = (renderDistance + 7) / 8 + 1; // Regionen, die den rd-Kreis noch schneiden

    if (camRX != farRegionScanCamRX_ || camRZ != farRegionScanCamRZ_) {
        farRegionScanCamRX_ = camRX;
        farRegionScanCamRZ_ = camRZ;
        farRegionScanRing_  = innerR;
    }

    // Distanz Kamera-Chunk → nächster Chunk der Region (identisch zum Release-
    // Prädikat in drawChunksRegions, damit Streaming und Freigabe zusammenpassen).
    auto minChunkDist = [&](int rx, int rz) {
        const int nearCX = std::clamp(camCX, rx * 8, rx * 8 + 7);
        const int nearCZ = std::clamp(camCZ, rz * 8, rz * 8 + 7);
        return std::max(std::abs(nearCX - camCX), std::abs(nearCZ - camCZ));
    };

    int created = 0;
    bool outOfCapacity = false;
    int ringsScanned = 0;
    constexpr int maxRingsPerCall = 8;

    while (farRegionScanRing_ <= outerR && ringsScanned < maxRingsPerCall &&
           created < maxNewPerCall && !outOfCapacity) {
        const int r = farRegionScanRing_;

        auto tryRegion = [&](int rx, int rz) {
            if (created >= maxNewPerCall || outOfCapacity) return;
            if (minChunkDist(rx, rz) > renderDistance) return; // Ecken-Region außerhalb
            const int64_t k = key(rx, rz);
            if (farRegionState_.count(k)) return;
            if (enqueueFarRegionRequest(rx, rz)) {
                FarRegionTile t;
                t.inFlight = true;
                farRegionState_[k] = t;
                ++created;
            } else {
                outOfCapacity = true; // Loader voll → Abbruch, Ring bleibt stehen
            }
        };

        for (int dx = -r; dx <= r; ++dx) { tryRegion(camRX + dx, camRZ - r); tryRegion(camRX + dx, camRZ + r); }
        for (int dz = -r + 1; dz <= r - 1; ++dz) { tryRegion(camRX - r, camRZ + dz); tryRegion(camRX + r, camRZ + dz); }

        if (created >= maxNewPerCall || outOfCapacity) break;
        ++farRegionScanRing_;
        ++ringsScanned;
    }

    statFarRegions_.store(static_cast<int>(farRegionState_.size()), std::memory_order_relaxed);
    return created;
}

void ChunkManager::updateFarRegions(int camCX, int camCZ, int fullRadius,
                                    int renderDistance, int budget) {
    const int camRX = camCX >> 3, camRZ = camCZ >> 3;
    const int innerR = farRegionInnerRadius(fullRadius);

    for (auto it = farRegionState_.begin(); it != farRegionState_.end(); ) {
        const int rx = static_cast<int>(it->first >> 32);
        const int rz = static_cast<int>(static_cast<int32_t>(it->first & 0xFFFFFFFFll));
        const int dR = std::max(std::abs(rx - camRX), std::abs(rz - camRZ));
        const int nearCX = std::clamp(camCX, rx * 8, rx * 8 + 7);
        const int nearCZ = std::clamp(camCZ, rz * 8, rz * 8 + 7);
        const int minDist = std::max(std::abs(nearCX - camCX), std::abs(nearCZ - camCZ));
        FarRegionTile& t = it->second;

        // Hinter der Release-Marge (rd+2 — EXAKT das Draw-Release-Prädikat in
        // drawChunksRegions) → Eintrag weg; die GPU-Buffer räumt der Draw-Pfad.
        if (minDist > renderDistance + 2) {
            it = farRegionState_.erase(it);
            continue;
        }

        // Region in die chunk-granulare Zone gerückt → Übernahme (D2/D3): das
        // Region-Tile bleibt sichtbar (Überlappung ist bit-identisch), bis alle
        // 64 Chunk-Keys committed sind, plus kurze Karenz für die GPU-Uploads.
        if (dR < innerR) {
            t.takeover = true;
            bool complete = true;
            for (int s = 0; s < 64 && complete; ++s) {
                const int cx = rx * 8 + (s & 7), cz = rz * 8 + (s >> 3);
                const int64_t ck = key(cx, cz);
                if (Chunk* c = getChunk(cx, cz)) {
                    if (c->uploadedLod < 0) complete = false; // Voxel-Mesh noch nicht committed
                } else {
                    auto ft = farState_.find(ck);
                    if (ft == farState_.end() || ft->second.inFlight) complete = false;
                }
            }
            if (!complete) {
                t.releaseDelay = 0;
            } else {
                if (t.releaseDelay < 3) ++t.releaseDelay; // ~12 Ticks Karenz, ohne uint8-Wrap
                // Freigabe erst bei KOMPLETT leerer Upload-Queue: der Zähler ist
                // global — bei Teil-Backlog (<= 64) könnten genau die eigenen 64
                // Ersatz-Tiles noch ausstehen (Region verschwände vor dem Ersatz →
                // Blink-Loch beim Flug). Die Überlappung ist dank Polygon-Offset
                // unsichtbar, spätes Freigeben kostet nichts Sichtbares.
                if (t.releaseDelay >= 3 &&
                    render::RegionMeshStore::pendingUploadCount() == 0) {
                    if (render::RegionMeshStore::enabled()) {
                        ChunkMeshUploadRequest rel;
                        rel.chunkX     = rx * 8;
                        rel.chunkZ     = rz * 8;
                        rel.regionTile = true; // leer = FarRegion-Slot + GL freigeben
                        render::RegionMeshStore::enqueue(std::move(rel));
                    }
                    it = farRegionState_.erase(it);
                    continue;
                }
            }
            ++it;
            continue;
        }
        t.takeover     = false; // wieder rausgeflogen (Kamera zurückgewichen)
        t.releaseDelay = 0;

        // rebuildAll-Support: budgetierter Re-Request.
        if (!t.inFlight && t.dirty && budget > 0) {
            if (enqueueFarRegionRequest(rx, rz)) {
                t.inFlight = true;
                t.dirty    = false;
                --budget;
            }
        }
        ++it;
    }
    statFarRegions_.store(static_cast<int>(farRegionState_.size()), std::memory_order_relaxed);
}

int ChunkManager::desiredLodForDistance(int dist) const {
    // Bänder aus game.json (setLodBands), Defaults: 2/5/9/15/21. Näher = feiner;
    // ferne Chunks kollabieren zu groben block-merged Meshes (Flat-Farbe).
    //   <= b0 → LOD 0 (full greedy, textured)
    //   <= b1 → LOD 1 (greedy, skip buried slices, textured)
    //   <= b2 → LOD 3 (greedy, aggressive skip, textured)
    //   <= b3 → LOD 4 (block-merged 2x, flat colour)
    //   <= b4 → LOD 5 (block-merged 4x)
    //   sonst → LOD 6 (block-merged 8x)
    if (dist <= lodBands_[0]) return 0;
    if (dist <= lodBands_[1]) return 1;
    if (dist <= lodBands_[2]) return 3;
    if (dist <= lodBands_[3]) return 4;
    if (dist <= lodBands_[4]) return 5;
    return 6;
}

void ChunkManager::updateChunkLods(int camCX, int camCZ) {
    // Budget per tick: a big LOD-band shift (e.g. after fast travel) must not enqueue
    // thousands of rebuilds at once and flood the loader. Nearest chunks are handled
    // first over successive ticks (iteration order is arbitrary but distance-gated).
    int budget = 48;
    for (auto& [k, chunk] : chunks_) {
        if (budget <= 0) break;
        if (chunk->uploadedLod < 0) continue;   // never built / first load in flight
        if (inFlight_.count(k)) continue;       // a rebuild is already pending

        int dist = std::max(std::abs(chunk->getChunkX() - camCX),
                            std::abs(chunk->getChunkZ() - camCZ));
        int want = desiredLodForDistance(dist);

        if (want == chunk->uploadedLod) {
            chunk->lodAnchorDist = dist;        // re-anchor while stable
            continue;
        }
        // Hysteresis: only switch LOD once the camera has moved >= 2 chunks from the
        // distance at which the current LOD was chosen → no re-mesh ping-pong when
        // the camera hovers on a band boundary.
        if (chunk->lodAnchorDist >= 0 && std::abs(dist - chunk->lodAnchorDist) < 2)
            continue;

        // Low priority: fresh loads and edits (high priority) keep precedence.
        if (requestMeshRebuild(chunk->getChunkX(), chunk->getChunkZ(), want, false)) {
            chunk->lodAnchorDist = dist;        // only commit the anchor if enqueued
            --budget;
        }
    }
}

void ChunkManager::checkDirtyChunks(int camCX, int camCZ) {
    for (auto& [k, chunk] : chunks_) {
        if (chunk->isDirty() && !inFlight_.count(k)) {
            int dist = std::max(std::abs(chunk->getChunkX() - camCX),
                                std::abs(chunk->getChunkZ() - camCZ));
            requestMeshRebuild(chunk->getChunkX(), chunk->getChunkZ(),
                               desiredLodForDistance(dist), true);
        }
    }
}

void ChunkManager::drawChunks(Camera& cam, const Window& win, const BlockLib& blockLib, int renderDistance,
                              int occlusionRadius, const render::FogParams& fog) {
    // Region-Batching aktiv → eigener Pfad (ein MultiDraw pro Region-Bucket).
    if (render::RegionMeshStore::enabled()) {
        drawChunksRegions(cam, win, blockLib, renderDistance, occlusionRadius, fog);
        return;
    }

    // Iterates MeshLibrary::chunkMeshes_ (render-thread-only) — no access to chunks_.
    // Render style + primitive are derived per chunk from its built LOD
    // (gpuMesh.lodLevel), which was set by the global LOD at load time.
    const auto& meshMap = MeshLibrary::getChunkMeshMap();
    if (meshMap.empty()) return;

    Shader& shader = ShaderLibrary::get(ShaderType::CHUNK_SHADER);
    shader.use();

    glm::mat4 proj     = win.getProjektion();
    glm::mat4 view     = cam.GetViewMatrixFromSnapshot();
    glm::mat4 viewProj = proj * view; // absolute — used for frustum + camera position
    shader.setInt("uTexArray", 0);

    // Camera world position + forward from the snapshot view matrix (thread-safe).
    // Position → render-distance test; forward → rotation detection for occlusion.
    glm::mat4 invView = glm::inverse(view);
    glm::vec3 camPos  = glm::vec3(invView[3]);
    glm::vec3 camFwd  = -glm::normalize(glm::vec3(invView[2]));
    int camCX = static_cast<int>(std::floor(camPos.x / CHUNK_SIZE));
    int camCZ = static_cast<int>(std::floor(camPos.z / CHUNK_SIZE));
    Frustum frustum = extractFrustum(viewProj);

    // Camera-relative "floating origin" (see RenderRebase.h): draw all chunk geometry
    // relative to a coarse origin that tracks the camera so float32 positions stay small
    // and don't jitter at km distances. uChunkOrigin and the occlusion boxes are shifted
    // by -rebase; the +rebase folded into the view matrix cancels it, so the world
    // positions the GPU computes are exact. Frustum/camPos above stay in absolute space
    // (cull is translation-invariant; a chunk-granularity test needs no extra precision).
    glm::vec3 rebase      = renderRebase::originFor(camPos);
    glm::mat4 viewProjRel = proj * glm::translate(view, rebase);
    shader.setMat4("uViewProj", viewProjRel);

    // Fog: Distanz wird im Shader gegen die rebase-relative Kameraposition gemessen.
    shader.setVec3("uCamPosRel", camPos - rebase);
    shader.setVec3("uFogColor", fog.color);
    shader.setFloat("uFogStart", fog.start);
    shader.setFloat("uFogEnd", fog.end);

    // Texture-Array (Unit 0) + Block-Palette als Textur (Unit 1, 16×64 RGBA).
    int count = blockLib.blockCount();
    int boundTexArray = -1;
    for (int id = 1; id < count && boundTexArray < 0; ++id)
        if (blockLib.getBlockDef(id).textureManagerID >= 0)
            boundTexArray = blockLib.getBlockDef(id).textureManagerID;
    if (boundTexArray >= 0)
        TextureManager::bindTextureArray(boundTexArray, 0);

    glBindSampler(0, chunkSampler());


    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, blockPaletteTex(blockLib));
    glActiveTexture(GL_TEXTURE0);
    shader.setInt("uPalette", 1);

    // Persistent per-chunk occlusion state (render thread only). Keyed by chunk key.
    static std::unordered_map<int64_t, OcclState> occl;

    static unsigned frameCounter = 0;
    ++frameCounter;

    // While the camera is rotating, the set of occluders changes every frame, so
    // chunks coming out from behind others (disocclusion) would pop in one query
    // round-trip late. Detect rotation (forward vector changed beyond ~1.3°) and, on
    // those frames, force-draw all candidates — occlusion culling resumes its full
    // effect once the view settles. Errs toward drawing → no missing chunks on turns.
    static glm::vec3 prevFwd(0.0f);
    static bool      havePrevFwd = false;
    bool rotating = havePrevFwd && glm::dot(camFwd, prevFwd) < 0.99973f; // cos(~1.33°)
    prevFwd = camFwd;
    havePrevFwd = true;

    // --- Gather draw candidates: distance + frustum cull; collect far meshes to free.
    struct DrawItem {
        int64_t k;
        const ChunkGpuMesh* mesh;
        glm::vec3 origin, mn, mx;
        int  dist;
        bool camInside;
    };
    std::vector<DrawItem> items;
    items.reserve(meshMap.size());
    std::vector<std::pair<int,int>> toRelease;

    for (const auto& [k, gpuMesh] : meshMap) {
        if (!gpuMesh.valid) continue;

        // Render distance (Chebyshev, in chunks): too far → release its GPU mesh.
        int dist = std::max(std::abs(gpuMesh.chunkX - camCX),
                            std::abs(gpuMesh.chunkZ - camCZ));
        if (dist > renderDistance) {
            toRelease.emplace_back(gpuMesh.chunkX, gpuMesh.chunkZ);
            continue;
        }

        // Frustum culling: skip chunks outside the view cone. Origin stays at chunk
        // Y=0 (vertex Y is absolute 0..511 chunk-local); the cull AABB uses the mesh's
        // tight [minY, maxY] band so chunks above/below the cone are rejected.
        glm::vec3 origin(gpuMesh.chunkX * CHUNK_SIZE, 0.0f, gpuMesh.chunkZ * CHUNK_SIZE);
        glm::vec3 mn(origin.x, static_cast<float>(gpuMesh.minY), origin.z);
        glm::vec3 mx(origin.x + CHUNK_SIZE,
                     static_cast<float>(gpuMesh.maxY) + 1.0f,
                     origin.z + CHUNK_SIZE);
        if (!aabbInFrustum(frustum, mn, mx)) continue;

        // Camera inside the (slightly expanded) AABB → the box would be clipped by the
        // near plane, making the occlusion test unreliable. Force-draw such chunks.
        bool camInside = camPos.x >= mn.x - 1.0f && camPos.x <= mx.x + 1.0f &&
                         camPos.y >= mn.y - 1.0f && camPos.y <= mx.y + 1.0f &&
                         camPos.z >= mn.z - 1.0f && camPos.z <= mx.z + 1.0f;

        items.push_back({k, &gpuMesh, origin, mn, mx, dist, camInside});
    }

    // Front-to-back: nearer chunks rasterise first so they occlude the rest.
    std::sort(items.begin(), items.end(),
              [](const DrawItem& a, const DrawItem& b){ return a.dist < b.dist; });

    // --- Resolve last frame's occlusion queries (no stall: skip if not yet ready).
    for (const DrawItem& it : items) {
        OcclState& st = occl[it.k];

        // A chunk that was NOT a frustum candidate last frame just rotated/moved into
        // view; its stored visibility is stale. Also, while the camera is rotating we
        // force-draw every candidate (see `rotating` above). Either way: draw now and
        // discard the stale query — otherwise it would pop in 1+ frames late on turns.
        bool justEntered = (st.lastSeen != frameCounter - 1);
        st.lastSeen = frameCounter;
        if (justEntered || rotating) {
            st.visible = true;
            st.pending = false;   // discard the stale query result
            continue;
        }

        if (st.pending && st.query) {
            GLuint avail = 0;
            glGetQueryObjectuiv(st.query, GL_QUERY_RESULT_AVAILABLE, &avail);
            if (avail) {
                GLuint res = 0;
                glGetQueryObjectuiv(st.query, GL_QUERY_RESULT, &res);
                st.visible = (res != 0);
                st.pending = false;
            }
        }
    }

    // --- Pass A: draw the chunks marked visible (writes colour + depth).
    // Backface culling for the chunk pass only: the mesher winds quads CW as seen from
    // outside, so the visible outer side is GL_BACK → cull GL_FRONT. Restored below.
    glEnable(GL_CULL_FACE);
    glCullFace(GL_FRONT);

    int lastRenderMode = -1; // set uRenderMode only when it actually changes
    for (const DrawItem& it : items) {
        OcclState& st = occl[it.k];
        if (it.camInside) st.visible = true; // never cull the chunk we're standing in
        if (!st.visible) continue;

        const ChunkGpuMesh& gm = *it.mesh;
        shader.setVec3("uChunkOrigin", it.origin - rebase);
        int renderMode = gm.lodLevel <= CHUNK_TEXTURE_MAX_LOD ? 0 : 1;
        if (renderMode != lastRenderMode) {
            shader.setInt("uRenderMode", renderMode);
            lastRenderMode = renderMode;
        }

        glBindVertexArray(gm.vao);
        if (gm.lodLevel >= CHUNK_POINT_LOD) {
            glPointSize(4.0f);
            glDrawArrays(GL_POINTS, 0, gm.vertexCount);
        } else {
            glDrawElements(GL_TRIANGLES, gm.indexCount, GL_UNSIGNED_INT, nullptr);
        }
        ++drawstats::drawCalls;
        ++drawstats::subDraws;
    }

    // --- Pass B: re-test every candidate's bounding box for next frame. Depth test
    // on, colour/depth writes off, no face culling → "any sample passed" tells us
    // whether the box is visible against the depth filled in pass A.
    OcclusionGL& occGL = occlusionGL();
    glDisable(GL_CULL_FACE);
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glDepthMask(GL_FALSE);
    glUseProgram(occGL.program);
    glUniformMatrix4fv(occGL.uViewProj, 1, GL_FALSE, &viewProjRel[0][0]);
    glBindVertexArray(occGL.vao);

    for (const DrawItem& it : items) {
        OcclState& st = occl[it.k];
        if (it.camInside) { st.pending = false; continue; } // tested as always-visible
        if (!st.query) glGenQueries(1, &st.query);
        // Same camera-relative origin as the geometry drawn in pass A (see rebase above).
        glm::vec3 bmn = it.mn - rebase;
        glm::vec3 bmx = it.mx - rebase;
        glUniform3f(occGL.uBoxMin, bmn.x, bmn.y, bmn.z);
        glUniform3f(occGL.uBoxMax, bmx.x, bmx.y, bmx.z);
        glBeginQuery(GL_ANY_SAMPLES_PASSED, st.query);
        glDrawElements(GL_TRIANGLES, 36, GL_UNSIGNED_INT, nullptr);
        glEndQuery(GL_ANY_SAMPLES_PASSED);
        st.pending = true;
        ++drawstats::occlQueries;
    }

    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDepthMask(GL_TRUE);

    // --- Free far meshes and their occlusion queries.
    for (const auto& [cx, cz] : toRelease) {
        int64_t rk = key(cx, cz);
        auto qit = occl.find(rk);
        if (qit != occl.end()) {
            if (qit->second.query) glDeleteQueries(1, &qit->second.query);
            occl.erase(qit);
        }
        MeshLibrary::releaseChunkMesh(cx, cz);
    }

    glBindVertexArray(0);
    glBindSampler(0, 0);
    glCullFace(GL_BACK);      // restore GL defaults for the next pass
    glDisable(GL_CULL_FACE);
}

void ChunkManager::drawChunksRegions(Camera& cam, const Window& win, const BlockLib& blockLib,
                                     int renderDistance, int occlusionRadius,
                                     const render::FogParams& fog) {
    // Spiegelt drawChunks, arbeitet aber auf RegionMeshStore::regions() (render-thread-
    // only): ein glMultiDrawElementsBaseVertex pro Region-Bucket statt ein Draw pro
    // Chunk, und eine Occlusion-Query pro Region statt pro Chunk.
    using render::Region;
    using render::RegionBucket;
    using render::BucketKind;
    using render::RegionMeshStore;

    // glMultiDrawElementsBaseVertex ist core seit GL 3.2 → im 3.3-Context garantiert.
    // Defensiver Einmal-Check gegen kaputte Treiber/Loader.
    static bool mdChecked = false;
    if (!mdChecked) {
        mdChecked = true;
        if (!glMultiDrawElementsBaseVertex || !glMultiDrawArrays)
            std::cerr << "[ChunkManager] glMultiDrawElementsBaseVertex/glMultiDrawArrays "
                         "nicht geladen — Region-Rendering wird nichts zeichnen!" << std::endl;
    }

    auto& regionMap = RegionMeshStore::regions();
    if (regionMap.empty()) return;

    Shader& shader = ShaderLibrary::get(ShaderType::CHUNK_REGION_SHADER);
    shader.use();

    glm::mat4 proj     = win.getProjektion();
    glm::mat4 view     = cam.GetViewMatrixFromSnapshot();
    glm::mat4 viewProj = proj * view; // absolute — used for frustum + camera position
    shader.setInt("uTexArray", 0);

    glm::mat4 invView = glm::inverse(view);
    glm::vec3 camPos  = glm::vec3(invView[3]);
    glm::vec3 camFwd  = -glm::normalize(glm::vec3(invView[2]));
    int camCX = static_cast<int>(std::floor(camPos.x / CHUNK_SIZE));
    int camCZ = static_cast<int>(std::floor(camPos.z / CHUNK_SIZE));
    Frustum frustum = extractFrustum(viewProj);

    // Camera-relative "floating origin" — identisch zum per-Chunk-Pfad (s. drawChunks).
    glm::vec3 rebase      = renderRebase::originFor(camPos);
    glm::mat4 viewProjRel = proj * glm::translate(view, rebase);
    shader.setMat4("uViewProj", viewProjRel);

    shader.setVec3("uCamPosRel", camPos - rebase);
    shader.setVec3("uFogColor", fog.color);
    shader.setFloat("uFogStart", fog.start);
    shader.setFloat("uFogEnd", fog.end);
    // GLSL-Uniforms defaulten auf 0 — ohne explizites Set kollabiert alle Geometrie auf x=z=0.
    shader.setFloat("uCoordScaleXZ", 1.0f);

    // Texture-Array (Unit 0) + Block-Palette als Textur (Unit 1, 16×64 RGBA).
    int count = blockLib.blockCount();
    int boundTexArray = -1;
    for (int id = 1; id < count && boundTexArray < 0; ++id)
        if (blockLib.getBlockDef(id).textureManagerID >= 0)
            boundTexArray = blockLib.getBlockDef(id).textureManagerID;
    if (boundTexArray >= 0)
        TextureManager::bindTextureArray(boundTexArray, 0);
    glBindSampler(0, chunkSampler());
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, blockPaletteTex(blockLib));
    glActiveTexture(GL_TEXTURE0);
    shader.setInt("uPalette", 1);

    static unsigned frameCounter = 0;
    ++frameCounter;

    // Rotations-Erkennung wie im per-Chunk-Pfad: beim Drehen alle Kandidaten zeichnen,
    // sonst poppen disoccludete Regionen eine Query-Latenz zu spät auf.
    static glm::vec3 prevFwd(0.0f);
    static bool      havePrevFwd = false;
    bool rotating = havePrevFwd && glm::dot(camFwd, prevFwd) < 0.99973f; // cos(~1.33°)
    prevFwd = camFwd;
    havePrevFwd = true;

    // Translations-Erkennung: Rotation allein reicht nicht — beim geraden
    // Vorwärtsflug klebte eine als verdeckt markierte Region sonst unsichtbar
    // fest, bis man rotiert oder sie das Frustum verlässt. Jeder Kamera-Chunk-
    // Wechsel erzwingt eine Neubewertung (gleiches Muster wie `rotating`).
    static int prevCamCX = INT_MIN, prevCamCZ = INT_MIN;
    bool movedChunk = prevCamCX != INT_MIN && (camCX != prevCamCX || camCZ != prevCamCZ);
    prevCamCX = camCX;
    prevCamCZ = camCZ;

    constexpr int   RS = render::REGION_SIZE_CHUNKS;                 // 8 Chunks
    constexpr float RW = static_cast<float>(RS * CHUNK_SIZE);        // 128 Blöcke

    struct DrawItem {
        Region*   region;
        glm::vec3 mn, mx;
        int       dist;
        bool      camInside;
        bool      noQuery;   // keine Occlusion-Query: Fernband oder O-Toggle aus
    };
    std::vector<DrawItem> items;
    items.reserve(regionMap.size());
    std::vector<int64_t> toRelease;

    for (auto& [rk, region] : regionMap) {
        // Leergeräumte Regionen (alle Slots released) aufräumen.
        if (region.chunkCount <= 0) {
            toRelease.push_back(rk);
            continue;
        }

        // Distanz = Chebyshev vom Kamera-Chunk zum NÄCHSTEN Chunk der Region
        // (Kamera-Chunk aufs Region-Rechteck geklemmt).
        int nearCX = std::clamp(camCX, region.regionX * RS, region.regionX * RS + RS - 1);
        int nearCZ = std::clamp(camCZ, region.regionZ * RS, region.regionZ * RS + RS - 1);
        int dist = std::max(std::abs(nearCX - camCX), std::abs(nearCZ - camCZ));
        if (dist > renderDistance) {
            // Release-Marge +2: ausgerichtet auf die farState_-Erase-Marge, sonst
            // reißen beim Zurückfliegen Loch-Ringe (Tile-State weg, Slot auch weg,
            // aber kein Re-Stream, weil der Cursor schon drüber hinaus ist).
            if (dist > renderDistance + 2)
                toRelease.push_back(rk);
            continue;
        }

        glm::vec3 mn(region.regionX * RW, static_cast<float>(region.minY), region.regionZ * RW);
        glm::vec3 mx(mn.x + RW, static_cast<float>(region.maxY) + 1.0f, mn.z + RW);
        if (!aabbInFrustum(frustum, mn, mx)) continue;

        bool camInside = camPos.x >= mn.x - 1.0f && camPos.x <= mx.x + 1.0f &&
                         camPos.y >= mn.y - 1.0f && camPos.y <= mx.y + 1.0f &&
                         camPos.z >= mn.z - 1.0f && camPos.z <= mx.z + 1.0f;

        // Queries nur fürs teure Nahband (dist <= occlusionRadius; < 0 = O-Toggle
        // aus). Mid-/Fernband wird IMMER gezeichnet: die flache LOD-Geometrie ist
        // billiger zu zeichnen als zu testen, und Queries gegen die groben (zu
        // hohen) LOD-Meshes davor erzeugen dauerhafte Silhouetten-Löcher.
        const bool noQuery = occlusionRadius < 0 || dist > occlusionRadius;

        items.push_back({&region, mn, mx, dist, camInside, noQuery});
    }

    // Front-to-back: nähere Regionen füllen den Depth-Buffer zuerst.
    std::sort(items.begin(), items.end(),
              [](const DrawItem& a, const DrawItem& b){ return a.dist < b.dist; });

    // --- Letzte Occlusion-Queries auflösen (1-Frame-Latenz, kein Stall).
    for (const DrawItem& it : items) {
        Region& r = *it.region;
        bool justEntered = (r.lastSeen != frameCounter - 1);
        r.lastSeen = frameCounter;
        // Query-freie Regionen: immer sichtbar, nie eine Query offen lassen (deckt
        // auch stale pending-Queries ehemals gemischter/naher Regionen ab).
        if (it.noQuery) {
            r.visible = true;
            r.pending = false;
            continue;
        }
        if (justEntered || rotating || movedChunk) {
            r.visible = true;
            r.pending = false;
            continue;
        }
        if (r.pending && r.query) {
            GLuint avail = 0;
            glGetQueryObjectuiv(r.query, GL_QUERY_RESULT_AVAILABLE, &avail);
            if (avail) {
                GLuint res = 0;
                glGetQueryObjectuiv(r.query, GL_QUERY_RESULT, &res);
                r.visible = (res != 0);
                r.pending = false;
            }
        }
    }

    // --- Pass A: sichtbare Regionen zeichnen (ein MultiDraw pro Bucket).
    glEnable(GL_CULL_FACE);
    glCullFace(GL_FRONT); // Mesher windet CW von außen gesehen (s. drawChunks)

    int lastRenderMode = -1;
    for (const DrawItem& it : items) {
        Region& r = *it.region;
        if (it.camInside) r.visible = true;
        if (!r.visible) continue;

        glm::vec3 regionOrigin(r.regionX * RW, 0.0f, r.regionZ * RW);
        shader.setVec3("uRegionOrigin", regionOrigin - rebase);

        for (int bi = 0; bi < static_cast<int>(BucketKind::COUNT); ++bi) {
            // TransparentTri läuft im eigenen Blending-Pass (Pass T, nach Pass B).
            if (bi == static_cast<int>(BucketKind::TransparentTri)) continue;
            RegionBucket& b = r.buckets[bi];
            if (b.liveCount == 0 || !b.vao) continue;
            const bool isPoints = bi == static_cast<int>(BucketKind::Points);

            // Per-Slot-Frustum-Trim: 64 billige AABB-Tests sparen Sub-Draws an den
            // Sichtkegel-Rändern (eine Region ist 128 m breit).
            b.counts.clear(); b.idxOffsets.clear(); b.baseVerts.clear(); b.firsts.clear();
            for (int s = 0; s < render::REGION_SLOT_COUNT; ++s) {
                const render::SlotAlloc& sa = b.slots[s];
                if (!sa.live || sa.usedVerts == 0) continue;
                glm::vec3 cmn(regionOrigin.x + (s & 7) * static_cast<float>(CHUNK_SIZE),
                              static_cast<float>(sa.minY),
                              regionOrigin.z + (s >> 3) * static_cast<float>(CHUNK_SIZE));
                glm::vec3 cmx(cmn.x + CHUNK_SIZE, static_cast<float>(sa.maxY) + 1.0f,
                              cmn.z + CHUNK_SIZE);
                if (!aabbInFrustum(frustum, cmn, cmx)) continue;

                if (isPoints) {
                    b.firsts.push_back(sa.verts.first);
                    b.counts.push_back(sa.usedVerts);
                } else {
                    b.counts.push_back(sa.usedIdx);
                    b.idxOffsets.push_back(reinterpret_cast<const void*>(
                        static_cast<intptr_t>(sa.idx.first) * static_cast<intptr_t>(sizeof(uint32_t))));
                    b.baseVerts.push_back(sa.verts.first);
                }
            }
            if (b.counts.empty()) continue;

            int renderMode = bi == static_cast<int>(BucketKind::TexturedTri) ? 0 : 1;
            if (renderMode != lastRenderMode) {
                shader.setInt("uRenderMode", renderMode);
                lastRenderMode = renderMode;
            }

            glBindVertexArray(b.vao);
            if (isPoints) {
                glPointSize(4.0f);
                glMultiDrawArrays(GL_POINTS, b.firsts.data(), b.counts.data(),
                                  static_cast<GLsizei>(b.counts.size()));
            } else {
                glMultiDrawElementsBaseVertex(GL_TRIANGLES, b.counts.data(), GL_UNSIGNED_INT,
                                              b.idxOffsets.data(),
                                              static_cast<GLsizei>(b.counts.size()),
                                              b.baseVerts.data());
            }
            ++drawstats::drawCalls;
            drawstats::subDraws += static_cast<int>(b.counts.size());
        }
    }

    // --- Fern-Region-Pool: EIN glMultiDrawElementsIndirect für ALLE sichtbaren
    // Region-Tiles (Phase 7 light). Origin kommt pro Command über das divisor-1-
    // Attribut, adressiert via baseInstance. Keine Occlusion-Queries (noQuery-Zone).
    {
        auto& pool = RegionMeshStore::farPoolEntries();
        if (!pool.empty()) {
            struct DrawElementsIndirectCommand {
                GLuint count, instanceCount, firstIndex; // firstIndex in ELEMENTEN!
                GLint  baseVertex;
                GLuint baseInstance;
            };
            static std::vector<DrawElementsIndirectCommand> cmds;
            static std::vector<glm::vec3> poolOrigins;
            static std::vector<int64_t>   poolRelease;
            cmds.clear(); poolOrigins.clear(); poolRelease.clear();

            for (auto& [prk, e] : pool) {
                if (!e.live || e.usedIdx == 0) continue;
                const int nearCX = std::clamp(camCX, e.regionX * RS, e.regionX * RS + RS - 1);
                const int nearCZ = std::clamp(camCZ, e.regionZ * RS, e.regionZ * RS + RS - 1);
                const int dist = std::max(std::abs(nearCX - camCX), std::abs(nearCZ - camCZ));
                if (dist > renderDistance) {
                    // Marge +2: ausgerichtet auf updateFarRegions (Zombie-Schutz).
                    if (dist > renderDistance + 2) poolRelease.push_back(prk);
                    continue;
                }
                glm::vec3 pmn(e.regionX * RW, static_cast<float>(e.minY), e.regionZ * RW);
                glm::vec3 pmx(pmn.x + RW, static_cast<float>(e.maxY) + 1.0f, pmn.z + RW);
                if (!aabbInFrustum(frustum, pmn, pmx)) continue;

                cmds.push_back({static_cast<GLuint>(e.usedIdx), 1u,
                                static_cast<GLuint>(e.idx.first),
                                static_cast<GLint>(e.verts.first),
                                static_cast<GLuint>(poolOrigins.size())});
                poolOrigins.push_back(glm::vec3(pmn.x, 0.0f, pmn.z) - rebase);
            }
            for (int64_t prk : poolRelease) RegionMeshStore::farPoolRelease(prk);

            if (!cmds.empty()) {
                Shader& farShader = ShaderLibrary::get(ShaderType::CHUNK_FARREGION_SHADER);
                farShader.use();
                farShader.setMat4("uViewProj", viewProjRel);
                farShader.setVec3("uCamPosRel", camPos - rebase);
                farShader.setFloat("uCoordScaleXZ", 16.0f);
                farShader.setInt("uRenderMode", 1);
                farShader.setInt("uPalette", 1); // Palette-Textur hängt schon auf Unit 1
                farShader.setVec3("uFogColor", fog.color);
                farShader.setFloat("uFogStart", fog.start);
                farShader.setFloat("uFogEnd", fog.end);

                // Depth-Bias in beiden Pfaden: Während der Übernahme überlappen
                // Pool-Tile und Chunk-Tiles; die Tiefen sind nicht bit-identisch
                // (eigener Shader-Pfad) → ohne Offset Z-Fighting. Positiv = nach
                // hinten: Chunk-Daten gewinnen; auf Fern-Distanz unsichtbar.
                glEnable(GL_POLYGON_OFFSET_FILL);
                glPolygonOffset(1.0f, 2.0f);

                if (RegionMeshStore::farPoolMDI() && glMultiDrawElementsIndirect) {
                    RegionMeshStore::farPoolStream(poolOrigins.data(), cmds.data(),
                                                   static_cast<int>(cmds.size()));
                    RegionMeshStore::farPoolBind();
                    glMultiDrawElementsIndirect(GL_TRIANGLES, GL_UNSIGNED_INT, nullptr,
                                                static_cast<GLsizei>(cmds.size()), 0);
                    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, 0);
                    ++drawstats::drawCalls;
                } else {
                    // Fallback (kUseFarPoolMDI=false oder MDI fehlt): gleiche
                    // Commands, aber Einzel-Draws mit Current-Value-Origin —
                    // kein Instanz-Attribut, kein Indirect-Buffer (Diagnose-A/B
                    // gegen Treiber-Eigenheiten; kostet ~200 Calls).
                    RegionMeshStore::farPoolBind();
                    for (size_t i = 0; i < cmds.size(); ++i) {
                        const glm::vec3& o = poolOrigins[cmds[i].baseInstance];
                        glVertexAttrib3f(1, o.x, o.y, o.z);
                        glDrawElementsBaseVertex(GL_TRIANGLES,
                            static_cast<GLsizei>(cmds[i].count), GL_UNSIGNED_INT,
                            reinterpret_cast<const void*>(
                                static_cast<intptr_t>(cmds[i].firstIndex) *
                                static_cast<intptr_t>(sizeof(uint32_t))),
                            cmds[i].baseVertex);
                    }
                    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, 0);
                    drawstats::drawCalls += static_cast<int>(cmds.size());
                }

                glPolygonOffset(0.0f, 0.0f);
                glDisable(GL_POLYGON_OFFSET_FILL);

                // Einmal-Probe: GL-Fehler des Pool-Pfads sichtbar machen (Treiber-
                // Eigenheiten bei baseInstance/Indirect wären sonst stumm).
                static bool glErrLogged = false;
                if (!glErrLogged) {
                    if (GLenum err = glGetError(); err != GL_NO_ERROR) {
                        glErrLogged = true;
                        std::cerr << "[ChunkManager] GL-Fehler nach Pool-Draw: 0x"
                                  << std::hex << err << std::dec << std::endl;
                    }
                }

                drawstats::subDraws       += static_cast<int>(cmds.size());
                drawstats::farRegionDraws += static_cast<int>(cmds.size());
            }
        }
    }

    // --- Pass B: EINE Occlusion-Box-Query pro Region (statt pro Chunk).
    OcclusionGL& occGL = occlusionGL();
    glDisable(GL_CULL_FACE);
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glDepthMask(GL_FALSE);
    glUseProgram(occGL.program);
    glUniformMatrix4fv(occGL.uViewProj, 1, GL_FALSE, &viewProjRel[0][0]);
    glBindVertexArray(occGL.vao);

    for (const DrawItem& it : items) {
        Region& r = *it.region;
        if (it.camInside) { r.pending = false; continue; }
        // Fernband/farOnly/Toggle-aus: keine Query (Phase 3 + Löcher-Fix).
        if (it.noQuery)   { r.pending = false; continue; }
        if (!r.query) glGenQueries(1, &r.query);
        // Box leicht aufblasen: Chunk-/Regionsgrenz-Flächen liegen EXAKT auf den
        // Box-Ebenen — koplanare Tiefen plus grobe Depth-Präzision auf km-Distanz
        // ließen den Selbsttest einer gerade gezeichneten Region sporadisch
        // durchfallen → Region blinkte beim Bewegen. 2 Blöcke Marge stellen die
        // Box-Front strikt VOR das eigene Terrain (echte Verdecker müssen die
        // Box ohnehin großflächig abdecken — Kosten: keine).
        constexpr float kBoxInflate = 2.0f;
        glm::vec3 bmn = it.mn - rebase - glm::vec3(kBoxInflate);
        glm::vec3 bmx = it.mx - rebase + glm::vec3(kBoxInflate);
        glUniform3f(occGL.uBoxMin, bmn.x, bmn.y, bmn.z);
        glUniform3f(occGL.uBoxMax, bmx.x, bmx.y, bmx.z);
        glBeginQuery(GL_ANY_SAMPLES_PASSED, r.query);
        glDrawElements(GL_TRIANGLES, 36, GL_UNSIGNED_INT, nullptr);
        glEndQuery(GL_ANY_SAMPLES_PASSED);
        r.pending = true;
        ++drawstats::occlQueries;
    }

    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDepthMask(GL_TRUE);

    // --- Pass T: Transparent-Buckets (Render-Layer TRANSPARENT). Regionen
    // back-to-front (items sind front-to-back sortiert → rückwärts iterieren),
    // Depth-Test AN aber KEIN Depth-Write, Standard-Alpha-Blending. Kein
    // per-Quad-Sorting (v1): Region-Sortierung + Depth-Test reichen für
    // Wasserflächen; Artefakte nur bei verschachtelten Transparenzen.
    {
        bool anyT = false;
        for (const DrawItem& it : items)
            if (it.region->buckets[static_cast<int>(BucketKind::TransparentTri)].liveCount > 0) {
                anyT = true;
                break;
            }
        if (anyT) {
            shader.use(); // Pass B hat das Occlusion-Programm gebunden
            shader.setInt("uRenderMode", 2); // flat MIT Palette-Alpha
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            glDepthMask(GL_FALSE);
            glEnable(GL_CULL_FACE);
            glCullFace(GL_FRONT); // Mesher-Winding wie in Pass A

            for (auto rit = items.rbegin(); rit != items.rend(); ++rit) {
                Region& r = *rit->region;
                if (!r.visible) continue;
                RegionBucket& b = r.buckets[static_cast<int>(BucketKind::TransparentTri)];
                if (b.liveCount == 0 || !b.vao) continue;

                glm::vec3 regionOrigin(r.regionX * RW, 0.0f, r.regionZ * RW);
                shader.setVec3("uRegionOrigin", regionOrigin - rebase);

                b.counts.clear(); b.idxOffsets.clear(); b.baseVerts.clear();
                for (int s = 0; s < render::REGION_SLOT_COUNT; ++s) {
                    const render::SlotAlloc& sa = b.slots[s];
                    if (!sa.live || sa.usedVerts == 0) continue;
                    glm::vec3 cmn(regionOrigin.x + (s & 7) * static_cast<float>(CHUNK_SIZE),
                                  static_cast<float>(sa.minY),
                                  regionOrigin.z + (s >> 3) * static_cast<float>(CHUNK_SIZE));
                    glm::vec3 cmx(cmn.x + CHUNK_SIZE, static_cast<float>(sa.maxY) + 1.0f,
                                  cmn.z + CHUNK_SIZE);
                    if (!aabbInFrustum(frustum, cmn, cmx)) continue;
                    b.counts.push_back(sa.usedIdx);
                    b.idxOffsets.push_back(reinterpret_cast<const void*>(
                        static_cast<intptr_t>(sa.idx.first) * static_cast<intptr_t>(sizeof(uint32_t))));
                    b.baseVerts.push_back(sa.verts.first);
                }
                if (b.counts.empty()) continue;

                glBindVertexArray(b.vao);
                glMultiDrawElementsBaseVertex(GL_TRIANGLES, b.counts.data(), GL_UNSIGNED_INT,
                                              b.idxOffsets.data(),
                                              static_cast<GLsizei>(b.counts.size()),
                                              b.baseVerts.data());
                ++drawstats::drawCalls;
                drawstats::subDraws += static_cast<int>(b.counts.size());
            }

            glDepthMask(GL_TRUE);
            glDisable(GL_CULL_FACE);
        }
    }

    // --- Ferne/leere Regionen freigeben (löscht Buffer + Query).
    for (int64_t rk : toRelease)
        RegionMeshStore::releaseRegion(rk);

    glBindVertexArray(0);
    glBindSampler(0, 0);
    glCullFace(GL_BACK);      // restore GL defaults for the next pass
    glDisable(GL_CULL_FACE);
}

void ChunkManager::setBlock(int wx, int wy, int wz, int blockId) {
    int cx = wx >> 4;
    int cz = wz >> 4;
    int lx = wx & 0xF;
    int lz = wz & 0xF;

    Chunk* chunk = getChunk(cx, cz);
    if (!chunk) return;
    // Noch nie committete Chunks nicht editieren (Worker-Generierung läuft):
    // für den Spieler unsichtbar, und die ankommenden genBlocks würden den
    // Edit ohnehin überschreiben (Edit-vs-Generierung-Race).
    if (chunk->uploadedLod < 0) return;
    chunk->setBlock(lx, wy, lz, blockId);
    chunk->markDirty();

    // Boundary block changed → the adjacent neighbour must re-cull as well.
    if (lx == 0)              { if (Chunk* n = getChunk(cx - 1, cz)) n->markDirty(); }
    if (lx == CHUNK_SIZE - 1) { if (Chunk* n = getChunk(cx + 1, cz)) n->markDirty(); }
    if (lz == 0)              { if (Chunk* n = getChunk(cx, cz - 1)) n->markDirty(); }
    if (lz == CHUNK_SIZE - 1) { if (Chunk* n = getChunk(cx, cz + 1)) n->markDirty(); }
}

void ChunkManager::rebuildAll() {
    for (auto& [k, chunk] : chunks_)
        chunk->markDirty();
    // Fern-Tiles: LOD/Anker invalidieren → updateFarTiles re-requestet sie budgetiert.
    for (auto& [k, ft] : farState_) {
        ft.lod        = -1;
        ft.anchorDist = -1;
    }
    // Fern-Regionen: dirty → updateFarRegions re-requestet budgetiert.
    for (auto& [k, frt] : farRegionState_)
        frt.dirty = true;
}

void ChunkManager::clearAll() {
    chunks_.clear();
    inFlight_.clear();
    farState_.clear();
    farScanCamCX_ = INT_MIN; // Ring-Scan neu beginnen
    farScanCamCZ_ = INT_MIN;
    farRegionState_.clear();
    farRegionScanCamRX_ = INT_MIN;
    farRegionScanCamRZ_ = INT_MIN;
}

void ChunkManager::unloadDistantChunks(int camCX, int camCZ, int renderDistance) {
    // Update thread: free block data + bookkeeping for chunks beyond the render
    // distance (Chebyshev). GPU meshes are released separately on the render thread
    // in drawChunks(). Once dropped, a chunk is only restored by a fresh load.
    for (auto it = chunks_.begin(); it != chunks_.end(); ) {
        const Chunk& chunk = *it->second;
        int dist = std::max(std::abs(chunk.getChunkX() - camCX),
                            std::abs(chunk.getChunkZ() - camCZ));
        if (dist > renderDistance) {
            inFlight_.erase(it->first);
            it = chunks_.erase(it);
        } else {
            ++it;
        }
    }
    statNearChunks_.store(static_cast<int>(chunks_.size()), std::memory_order_relaxed);
}

