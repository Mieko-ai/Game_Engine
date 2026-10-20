#include "ChunkMesher.h"
#include "Chunk.h"
#include <algorithm>
#include <array>
#include <tuple>

// Liefert die 8-bit paletteId: (renderLayer << 6) | textureID. packVertex
// splittet sie in die texId-Bits (Low-6) und die Layer-Bits 1..0 (High-2) —
// der Shader setzt sie wieder zusammen (Palette-Bank pro Render-Layer).
static int safeTexId(const BlockLib& lib, int blockId, int face) {
    if (blockId <= 0 || blockId >= lib.blockCount()) return 0;
    const BlockDef& d = lib.getBlockDef(blockId);
    return ((d.renderLayer & 0x3) << 6) | (d.textureID[face] & 0x3F);
}

// Render-Layer-Sicht: TRANSPARENT-Blöcke wandern in den eigenen Mesh-Strom und
// verdecken keine Nachbarflächen (Stein hinter Wasser bleibt sichtbar).
static bool transparentBlock(const BlockLib& lib, int blockId) {
    return blockId > 0 && blockId < lib.blockCount() &&
           lib.getBlockDef(blockId).renderLayer ==
               static_cast<uint8_t>(RenderLayer::TRANSPARENT);
}

static const int CS  = CHUNK_SIZE;   // 16
static const int CH  = CHUNK_HEIGHT; // 128

// Y-Quantisierung der lod-7-Zellen (16er-Zellen: äußere Chunk-Tiles + Region-
// Tiles) auf ein 4er-Raster, ROUND statt ceil (kein systematischer Versatz).
// Grund ist die Depth-Präzision, nicht die Optik: bei near 0.5 und 24-bit-Depth
// ist das Z-Quantum ≈ z²·1,2e-7 — ab ~3 km liegt eine 1-Block-Stufe UNTER der
// Auflösung, benachbarte Deckflächen würfeln dann pro Frame neu, wer vorne ist
// (Koplanar-Flimmern/"Moiré"). 4-Block-Stufen bleiben bis ~5,8 km eindeutig;
// weiter draußen mischt der Fog (>~90 %) den Rest weg. MUSS in buildFar UND
// buildFarRegion identisch sein — die Übernahme-Überlappung der beiden Pfade
// ist nur dann bit-identisch. Der eigentliche Fix (Reverse-Z + Float-Depth,
// Roadmap) macht die Quantisierung später überflüssig.
static const int FAR_Y_QUANT = 4;

// Face indices matching packed vertex format
static const int FACE_PX = 0; // +X
static const int FACE_NX = 1; // -X
static const int FACE_PY = 2; // +Y
static const int FACE_NY = 3; // -Y
static const int FACE_PZ = 4; // +Z
static const int FACE_NZ = 5; // -Z

static constexpr uint8_t FULL_BLOCK_VOLUME = 0b11111111;
// Requests without a Block_Data snapshot (worker generation) mesh what the chunk
// will hold after the commit, i.e. default-constructed Block_Data. Taken from the
// struct itself so the two can never drift apart while the half-slab integration
// test default is in place.
static constexpr uint8_t DEFAULT_BLOCK_VOLUME = Block_Data{}.blockVolume;

static uint8_t volumeAt(const std::vector<Block_Data>* blockData, std::size_t index) {
    return blockData && index < blockData->size()
        ? (*blockData)[index].blockVolume
        : DEFAULT_BLOCK_VOLUME;
}

int ChunkMesher::blockAt(const std::vector<BlockId>& blocks, int x, int y, int z) {
    if (x < 0 || x >= CS || y < 0 || y >= CH || z < 0 || z >= CS)
        return 0; // out of bounds = air
    return blocks[y * CS * CS + z * CS + x];
}

bool ChunkMesher::isSolidWorld(const std::vector<BlockId>& blocks, const NeighborMasks& nb,
                               int x, int y, int z) {
    if (y < 0 || y >= CH) return false;                 // world top/bottom = air
    if (x >= 0 && x < CS && z >= 0 && z < CS)
        return isSolid(blocks[y * CS * CS + z * CS + x]);
    // exactly one axis is one step outside → consult the neighbour mask
    if (x == CS && z >= 0 && z < CS) return !nb.pX.empty() && nb.pX[y * CS + z];
    if (x == -1 && z >= 0 && z < CS) return !nb.nX.empty() && nb.nX[y * CS + z];
    if (z == CS && x >= 0 && x < CS) return !nb.pZ.empty() && nb.pZ[y * CS + x];
    if (z == -1 && x >= 0 && x < CS) return !nb.nZ.empty() && nb.nZ[y * CS + x];
    return false;                                       // corners / further out
}




ChunkMeshData ChunkMesher::build(const std::vector<BlockId>& blocks,
                                  const BlockLib& lib,
                                  int lod,
                                  const NeighborMasks& nb,
                                  const std::vector<Block_Data>* blockData) {
    // Layer-Distanz-Culling (game.json maxDistanceChunks): Blöcke, deren Render-
    // Layer ab diesem LOD unsichtbar ist, wie Luft behandeln — EINE gefilterte
    // Kopie statt Sonderfällen in allen Meshern (65k-Scan « Meshing-Kosten).
    const std::vector<BlockId>* src = &blocks;
    std::vector<BlockId> filtered;
    if (lib.anyLayerCulledAt(lod)) {
        filtered = blocks;
        for (BlockId& id : filtered)
            if (id && lib.blockCulledAt(id, lod)) id = 0;
        src = &filtered;
    }

    // Sub-Block-Formen nur im feinsten Band meshen (s. setVolumeMaxLod). Der
    // Scan läuft dank Short-Circuit nur dort, wo buildVolume überhaupt in Frage
    // kommt — für die große Mehrheit der Chunks (LOD 2+) entfällt er ganz.
    auto hasPartialVolume = [&] {
        for (std::size_t i = 0; i < src->size(); ++i)
            if ((*src)[i] != Air && volumeAt(blockData, i) != FULL_BLOCK_VOLUME)
                return true;
        return false;
    };
    const bool wantVolume = lod <= volumeMaxLod_ && hasPartialVolume();


    ChunkMeshData d;
    if      (lod >= CHUNK_POINT_LOD) d = buildPoints(*src, lib, nb);
    else if (lod >= 7)               d = buildSilhouette(*src, lib);
    else if (lod >= 4)               d = buildMerged(*src, lib, 1 << (lod - 3));
    else if (wantVolume)             d = buildVolume(*src, blockData, lib, nb);
    else                             d = buildGreedy(*src, lib, lod >= 1, nb);
    d.lodLevel = lod; // exact requested lod drives render style/primitive in drawChunks


    // Tight vertical bounds from the packed vertices (y2 = bits 25..17). One scan
    // covers every LOD path; left at defaults for an empty mesh.
    if (!d.vertices.empty()) {
        int mn = CH * 2, mx = 0;
        for (uint32_t v : d.vertices) {
            int y = static_cast<int>((v >> 17) & 0x1FF);
            if (y < mn) mn = y;
            if (y > mx) mx = y;
        }
        d.minY = mn / 2;
        d.maxY = (mx + 1) / 2;
    }
    if (!d.verticesT.empty()) {
        int mn = CH * 2, mx = 0;
        for (uint32_t v : d.verticesT) {
            int y = static_cast<int>((v >> 17) & 0x1FF);
            if (y < mn) mn = y;
            if (y > mx) mx = y;
        }
        d.minYT = mn / 2;
        d.maxYT = (mx + 1) / 2;
    }
    return d;
}

// Helper: emit one quad into out, updating vertexBase
static void emitQuad(ChunkMeshData& out,
                     int x0, int y0, int z0,
                     int x1, int y1, int z1,
                     int x2, int y2, int z2,
                     int x3, int y3, int z3,
                     int face, int texId)
{
    uint32_t base = static_cast<uint32_t>(out.vertices.size());
    out.vertices.push_back(packVertex(x0 * 2, y0 * 2, z0 * 2, face, texId));
    out.vertices.push_back(packVertex(x1 * 2, y1 * 2, z1 * 2, face, texId));
    out.vertices.push_back(packVertex(x2 * 2, y2 * 2, z2 * 2, face, texId));
    out.vertices.push_back(packVertex(x3 * 2, y3 * 2, z3 * 2, face, texId));
    out.indices.push_back(base + 0);
    out.indices.push_back(base + 1);
    out.indices.push_back(base + 2);
    out.indices.push_back(base + 0);
    out.indices.push_back(base + 2);
    out.indices.push_back(base + 3);
}

// Like emitQuad, but inputs are already in half-block units (x2/y2/z2).
static void emitHalfQuad(ChunkMeshData& out,
                         int x0, int y0, int z0,
                         int x1, int y1, int z1,
                         int x2, int y2, int z2,
                         int x3, int y3, int z3,
                         int face, int texId)
{
    uint32_t base = static_cast<uint32_t>(out.vertices.size());
    out.vertices.push_back(packVertex(x0, y0, z0, face, texId));
    out.vertices.push_back(packVertex(x1, y1, z1, face, texId));
    out.vertices.push_back(packVertex(x2, y2, z2, face, texId));
    out.vertices.push_back(packVertex(x3, y3, z3, face, texId));
    out.indices.push_back(base + 0);
    out.indices.push_back(base + 1);
    out.indices.push_back(base + 2);
    out.indices.push_back(base + 0);
    out.indices.push_back(base + 2);
    out.indices.push_back(base + 3);
}

ChunkMeshData ChunkMesher::buildVolume(const std::vector<BlockId>& blocks,
                                        const std::vector<Block_Data>* blockData,
                                        const BlockLib& lib,
                                        const NeighborMasks& nb) {
    // The regular greedy mesher works on 1³ blocks. Here each block is expanded
    // logically to a 2×2×2 grid, but no expanded array is allocated. Six greedy
    // face passes merge all coplanar subvoxel faces with the same block ID.
    constexpr int SX = CS * 2;
    constexpr int SY = CH * 2;
    constexpr int SZ = CS * 2;
    constexpr int MAX_MASK = SY * SX; // largest plane: Y × X/Z

    struct SubCell {
        int id = Air;
        bool occupied = false;
    };
    auto bitFor = [](int x, int y, int z) -> uint8_t {
        return static_cast<uint8_t>(1u << (x + 2 * z + 4 * y));
    };
    auto inside = [](int x, int y, int z) {
        return x >= 0 && x < SX && y >= 0 && y < SY && z >= 0 && z < SZ;
    };
    auto sample = [&](int x, int y, int z) -> SubCell {
        if (inside(x, y, z)) {
            const int bx = x >> 1, by = y >> 1, bz = z >> 1;
            const std::size_t i = static_cast<std::size_t>(by * CS * CS + bz * CS + bx);
            const int id = blocks[i];
            const uint8_t volume = volumeAt(blockData, i);
            return {id, id != Air && (volume & bitFor(x & 1, y & 1, z & 1)) != 0};
        }

        // The face passes only sample one subcell across one horizontal chunk
        // boundary. NeighborMasks now carry the neighbour's 8-bit volume mask.
        if (y < 0 || y >= SY) return {};
        const int by = y >> 1;
        if (x == -1 && z >= 0 && z < SZ && !nb.nX.empty()) {
            const uint8_t v = nb.nX[by * CS + (z >> 1)];
            return {Air, (v & bitFor(1, y & 1, z & 1)) != 0};
        }
        if (x == SX && z >= 0 && z < SZ && !nb.pX.empty()) {
            const uint8_t v = nb.pX[by * CS + (z >> 1)];
            return {Air, (v & bitFor(0, y & 1, z & 1)) != 0};
        }
        if (z == -1 && x >= 0 && x < SX && !nb.nZ.empty()) {
            const uint8_t v = nb.nZ[by * CS + (x >> 1)];
            return {Air, (v & bitFor(x & 1, y & 1, 1)) != 0};
        }
        if (z == SZ && x >= 0 && x < SX && !nb.pZ.empty()) {
            const uint8_t v = nb.pZ[by * CS + (x >> 1)];
            return {Air, (v & bitFor(x & 1, y & 1, 0)) != 0};
        }
        return {};
    };

    ChunkMeshData out;
    ChunkMeshData tOut;
    auto dstFor = [&](int id) -> ChunkMeshData& {
        return transparentBlock(lib, id) ? tOut : out;
    };
    auto faceVisible = [&](int id, const SubCell& neighbour) {
        // Occupancy decides, NOT the block id: the empty subvoxels of a partial
        // block are air. Testing neighbour.id == Air here culled every face that
        // pointed into a block's own empty half — a slab lost its top and bottom
        // face and the terrain kept only the chunk's outer shell.
        if (!neighbour.occupied) return true;
        // Transparent face against anything solid stays hidden (water-to-water).
        if (transparentBlock(lib, id)) return false;
        // An opaque face stays visible through an in-chunk transparent neighbour.
        // At a chunk boundary its material is unknown (id reads as Air), so an
        // occupied mask cell conservatively occludes it — same behaviour as the
        // old NeighborMasks.
        return transparentBlock(lib, neighbour.id);
    };

    std::array<uint8_t, MAX_MASK> mask{};
    std::array<int, MAX_MASK> idMask{};
    for (int axis = 0; axis < 3; ++axis) {
        const int slices = axis == 0 ? SX : (axis == 1 ? SY : SZ);
        const int maxU = axis == 0 ? SZ : SX;
        const int maxV = axis == 1 ? SZ : SY;
        for (int dir : {-1, 1}) {
            const int face = axis == 0 ? (dir > 0 ? FACE_PX : FACE_NX)
                           : axis == 1 ? (dir > 0 ? FACE_PY : FACE_NY)
                                       : (dir > 0 ? FACE_PZ : FACE_NZ);
            for (int slice = 0; slice < slices; ++slice) {
                std::fill(mask.begin(), mask.end(), 0);
                for (int v = 0; v < maxV; ++v) {
                    for (int u = 0; u < maxU; ++u) {
                        int x, y, z;
                        if (axis == 0) { x = slice; y = v;     z = u; }
                        if (axis == 1) { x = u;     y = slice; z = v; }
                        if (axis == 2) { x = u;     y = v;     z = slice; }
                        const SubCell source = sample(x, y, z);
                        if (!source.occupied) continue;
                        const SubCell neighbour = sample(
                            x + (axis == 0 ? dir : 0),
                            y + (axis == 1 ? dir : 0),
                            z + (axis == 2 ? dir : 0));
                        if (!faceVisible(source.id, neighbour)) continue;
                        mask[v * maxU + u] = 1;
                        idMask[v * maxU + u] = source.id;
                    }
                }

                for (int v = 0; v < maxV; ++v) {
                    for (int u = 0; u < maxU;) {
                        if (!mask[v * maxU + u]) { ++u; continue; }
                        const int id = idMask[v * maxU + u];
                        int w = 1;
                        while (u + w < maxU && mask[v * maxU + u + w] &&
                               idMask[v * maxU + u + w] == id) ++w;
                        int h = 1;
                        bool rectangle = true;
                        while (rectangle && v + h < maxV) {
                            for (int du = 0; du < w; ++du) {
                                if (!mask[(v + h) * maxU + u + du] ||
                                    idMask[(v + h) * maxU + u + du] != id) {
                                    rectangle = false;
                                    break;
                                }
                            }
                            if (rectangle) ++h;
                        }

                        ChunkMeshData& dst = dstFor(id);
                        const int texId = safeTexId(lib, id, face);
                        if (axis == 0 && dir > 0)
                            emitHalfQuad(dst, slice + 1, v,     u,
                                              slice + 1, v,     u + w,
                                              slice + 1, v + h, u + w,
                                              slice + 1, v + h, u, face, texId);
                        else if (axis == 0)
                            emitHalfQuad(dst, slice, v,     u + w,
                                              slice, v,     u,
                                              slice, v + h, u,
                                              slice, v + h, u + w, face, texId);
                        else if (axis == 1 && dir > 0)
                            emitHalfQuad(dst, u,     slice + 1, v,
                                              u + w, slice + 1, v,
                                              u + w, slice + 1, v + h,
                                              u,     slice + 1, v + h, face, texId);
                        else if (axis == 1)
                            emitHalfQuad(dst, u,     slice, v + h,
                                              u + w, slice, v + h,
                                              u + w, slice, v,
                                              u,     slice, v, face, texId);
                        else if (dir > 0)
                            emitHalfQuad(dst, u + w, v,     slice + 1,
                                              u,     v,     slice + 1,
                                              u,     v + h, slice + 1,
                                              u + w, v + h, slice + 1, face, texId);
                        else
                            emitHalfQuad(dst, u,     v,     slice,
                                              u + w, v,     slice,
                                              u + w, v + h, slice,
                                              u,     v + h, slice, face, texId);

                        for (int dv = 0; dv < h; ++dv)
                            for (int du = 0; du < w; ++du)
                                mask[(v + dv) * maxU + u + du] = 0;
                        u += w;
                    }
                }
            }
        }
    }
    out.verticesT = std::move(tOut.vertices);
    out.indicesT = std::move(tOut.indices);
    return out;
// Fern-Meshes enthalten viele direkt benachbarte, koplanare Zellflächen.
// Diese Routine fasst Rechtecke mit gleicher Seite und gleichem Material
// verlustfrei zusammen. Die sichtbare Oberfläche und alle Zellgrenzen bleiben
// identisch; nur redundante Vertices/Indizes entfallen. So wird die Fern-Lod
// kleiner, ohne neue Höhenstufen oder Nähte zwischen Regionen einzuführen.
static void mergeCoplanarQuads(ChunkMeshData& mesh) {
    if (mesh.indices.size() < 12 || mesh.indices.size() % 6 != 0) return;

    struct Quad {
        int face = 0;
        int material = 0;
        int plane = 0;
        int a0 = 0, a1 = 0;
        int b0 = 0, b1 = 0;
    };
    auto unpackX = [](uint32_t v) { return static_cast<int>((v >> 27) & 0x1Fu); };
    auto unpackY = [](uint32_t v) { return static_cast<int>((v >> 18) & 0x1FFu); };
    auto unpackZ = [](uint32_t v) { return static_cast<int>((v >> 13) & 0x1Fu); };
    auto unpackFace = [](uint32_t v) { return static_cast<int>((v >> 10) & 0x7u); };
    auto unpackMaterial = [](uint32_t v) {
        return static_cast<int>((v >> 4) & 0x3Fu) |
               (static_cast<int>(v & 0xFu) << 6);
    };

    std::vector<Quad> quads;
    quads.reserve(mesh.indices.size() / 6);
    for (size_t i = 0; i + 5 < mesh.indices.size(); i += 6) {
        const uint32_t vi[4] = {mesh.indices[i], mesh.indices[i + 1],
                                mesh.indices[i + 2], mesh.indices[i + 5]};
        if (vi[0] >= mesh.vertices.size() || vi[1] >= mesh.vertices.size() ||
            vi[2] >= mesh.vertices.size() || vi[3] >= mesh.vertices.size())
            return; // Mesh-Format unerwartet: ursprüngliche Geometrie behalten.

        const uint32_t first = mesh.vertices[vi[0]];
        const int face = unpackFace(first);
        if (face > 5) return;
        const int material = unpackMaterial(first);

        int xs[4], ys[4], zs[4];
        for (int c = 0; c < 4; ++c) {
            const uint32_t v = mesh.vertices[vi[c]];
            if (unpackFace(v) != face || unpackMaterial(v) != material) return;
            xs[c] = unpackX(v); ys[c] = unpackY(v); zs[c] = unpackZ(v);
        }

        Quad q;
        q.face = face;
        q.material = material;
        if (face == 0 || face == 1) { // ±X: plane X, rectangle Z × Y
            for (int c = 1; c < 4; ++c) if (xs[c] != xs[0]) return;
            q.plane = xs[0];
            q.a0 = *std::min_element(zs, zs + 4); q.a1 = *std::max_element(zs, zs + 4);
            q.b0 = *std::min_element(ys, ys + 4); q.b1 = *std::max_element(ys, ys + 4);
        } else if (face == 2 || face == 3) { // ±Y: plane Y, rectangle X × Z
            for (int c = 1; c < 4; ++c) if (ys[c] != ys[0]) return;
            q.plane = ys[0];
            q.a0 = *std::min_element(xs, xs + 4); q.a1 = *std::max_element(xs, xs + 4);
            q.b0 = *std::min_element(zs, zs + 4); q.b1 = *std::max_element(zs, zs + 4);
        } else { // ±Z: plane Z, rectangle X × Y
            for (int c = 1; c < 4; ++c) if (zs[c] != zs[0]) return;
            q.plane = zs[0];
            q.a0 = *std::min_element(xs, xs + 4); q.a1 = *std::max_element(xs, xs + 4);
            q.b0 = *std::min_element(ys, ys + 4); q.b1 = *std::max_element(ys, ys + 4);
        }
        if (q.a0 == q.a1 || q.b0 == q.b1) return;
        quads.push_back(q);
    }

    bool changed = false;
    do {
        const size_t before = quads.size();

        // Horizontal runs: same plane/material and identical vertical (b) range.
        std::sort(quads.begin(), quads.end(), [](const Quad& a, const Quad& b) {
            return std::tie(a.face, a.material, a.plane, a.b0, a.b1, a.a0, a.a1) <
                   std::tie(b.face, b.material, b.plane, b.b0, b.b1, b.a0, b.a1);
        });
        std::vector<Quad> mergedA;
        mergedA.reserve(quads.size());
        for (const Quad& q : quads) {
            if (!mergedA.empty()) {
                Quad& p = mergedA.back();
                if (p.face == q.face && p.material == q.material && p.plane == q.plane &&
                    p.b0 == q.b0 && p.b1 == q.b1 && p.a1 == q.a0) {
                    p.a1 = q.a1;
                    continue;
                }
            }
            mergedA.push_back(q);
        }

        // Vertical runs: same plane/material and identical horizontal (a) range.
        std::sort(mergedA.begin(), mergedA.end(), [](const Quad& a, const Quad& b) {
            return std::tie(a.face, a.material, a.plane, a.a0, a.a1, a.b0, a.b1) <
                   std::tie(b.face, b.material, b.plane, b.a0, b.a1, b.b0, b.b1);
        });
        quads.clear();
        quads.reserve(mergedA.size());
        for (const Quad& q : mergedA) {
            if (!quads.empty()) {
                Quad& p = quads.back();
                if (p.face == q.face && p.material == q.material && p.plane == q.plane &&
                    p.a0 == q.a0 && p.a1 == q.a1 && p.b1 == q.b0) {
                    p.b1 = q.b1;
                    continue;
                }
            }
            quads.push_back(q);
        }
        changed = quads.size() < before;
    } while (changed);

    if (quads.size() * 6 >= mesh.indices.size()) return;

    ChunkMeshData compact;
    compact.lodLevel = mesh.lodLevel;
    compact.vertices.reserve(quads.size() * 4);
    compact.indices.reserve(quads.size() * 6);
    for (const Quad& q : quads) {
        const int a0 = q.a0, a1 = q.a1, b0 = q.b0, b1 = q.b1, p = q.plane;
        switch (q.face) {
            case 0: emitQuad(compact, p,b0,a0, p,b0,a1, p,b1,a1, p,b1,a0, q.face,q.material); break;
            case 1: emitQuad(compact, p,b0,a1, p,b0,a0, p,b1,a0, p,b1,a1, q.face,q.material); break;
            case 2: emitQuad(compact, a0,p,b0, a1,p,b0, a1,p,b1, a0,p,b1, q.face,q.material); break;
            case 3: emitQuad(compact, a0,p,b1, a1,p,b1, a1,p,b0, a0,p,b0, q.face,q.material); break;
            case 4: emitQuad(compact, a1,b0,p, a0,b0,p, a0,b1,p, a1,b1,p, q.face,q.material); break;
            default: emitQuad(compact, a0,b0,p, a1,b0,p, a1,b1,p, a0,b1,p, q.face,q.material); break;
        }
    }
    mesh.vertices.swap(compact.vertices);
    mesh.indices.swap(compact.indices);
}

ChunkMeshData ChunkMesher::buildGreedy(const std::vector<BlockId>& blocks,
                                        const BlockLib& lib,
                                        bool skipBuriedSlices,
                                        const NeighborMasks& nb) {
    ChunkMeshData out;
    out.lodLevel = skipBuriedSlices ? 1 : 0;

    // Transparent-Strom (Pass T): eigene Sammel-Struktur, am Ende nach
    // out.verticesT/indicesT verschoben. Greedy-Merge bleibt id-gekeyt —
    // gleiche ID ⇒ gleicher Layer ⇒ gleiches Ziel.
    ChunkMeshData tOut;
    auto dstFor = [&](int id) -> ChunkMeshData& {
        return transparentBlock(lib, id) ? tOut : out;
    };
    // Sichtbarkeitsregel der Render-Layer: Opaque-Face gegen alles Nicht-Opake
    // (Luft ODER transparent — Stein hinter Wasser bleibt sichtbar), Transparent-
    // Face nur gegen Luft (Wasser-an-Wasser wird unterdrückt). nMask = Nachbar
    // jenseits der Chunk-Grenze (die Maske kennt nur Solidität, v1).
    auto faceVisible = [&](int id, int nId, bool nMask) {
        if (transparentBlock(lib, id)) return nId == 0 && !nMask;
        return !(nMask || (nId != 0 && !transparentBlock(lib, nId)));
    };

    // For each axis (0=X, 1=Y, 2=Z) and direction (+/-):
    // We iterate "slices" perpendicular to that axis, build a 2D mask,
    // then apply greedy merging.

    // Axis descriptions:
    // axis 0 = X:  slice coord = x,  u = z,  v = y
    // axis 1 = Y:  slice coord = y,  u = x,  v = z
    // axis 2 = Z:  slice coord = z,  u = x,  v = y

    struct AxisDef {
        int sliceCount;
        // returns block at (slice, u, v) for this axis
        // returns neighbour block one step in the positive face direction
    };

    // Inline lambdas per axis direction ---

    // +Y faces (top): block solid, block above is air
    {
        std::array<bool, CS * CS> mask{};
        std::array<int,  CS * CS> idMask{};
        for (int y = 0; y < CH; y++) {
            // LOD 1-3: skip slices that have no exposed top face (all solid above)
            if (skipBuriedSlices && y < CH - 1) {
                bool anyExposed = false;
                for (int z = 0; z < CS && !anyExposed; z++)
                    for (int x = 0; x < CS && !anyExposed; x++)
                        if (int id0 = blockAt(blocks,x,y,z);
                            id0 && faceVisible(id0, blockAt(blocks,x,y+1,z), false))
                            anyExposed = true;
                if (!anyExposed) continue;
            }
            mask.fill(false);
            for (int z = 0; z < CS; z++)
                for (int x = 0; x < CS; x++) {
                    int id = blockAt(blocks, x, y, z);
                    if (id && faceVisible(id, blockAt(blocks, x, y+1, z), false)) {
                        mask[z*CS+x] = true;
                        idMask[z*CS+x] = id;
                    }
                }
            for (int z = 0; z < CS; z++) {
                for (int x = 0; x < CS; ) {
                    if (!mask[z*CS+x]) { x++; continue; }
                    int id = idMask[z*CS+x];
                    int texId = safeTexId(lib, id, FACE_PY);
                    int w = 1;
                    while (x+w < CS && mask[z*CS+x+w] && idMask[z*CS+x+w] == id) w++;
                    int h = 1;
                    bool ok = true;
                    while (ok && z+h < CS) {
                        for (int dx = 0; dx < w; dx++)
                            if (!mask[(z+h)*CS+x+dx] || idMask[(z+h)*CS+x+dx] != id) { ok=false; break; }
                        if (ok) h++;
                    }
                    // top face winding: CCW from above
                    emitQuad(dstFor(id),
                        x,   y+1, z,
                        x+w, y+1, z,
                        x+w, y+1, z+h,
                        x,   y+1, z+h,
                        FACE_PY, texId);
                    for (int dz = 0; dz < h; dz++)
                        for (int dx = 0; dx < w; dx++)
                            mask[(z+dz)*CS+x+dx] = false;
                    x += w;
                }
            }
        }
    }

    // -Y faces (bottom): block solid, block below is air
    {
        std::array<bool, CS * CS> mask{};
        std::array<int,  CS * CS> idMask{};
        for (int y = 0; y < CH; y++) {
            mask.fill(false);
            for (int z = 0; z < CS; z++)
                for (int x = 0; x < CS; x++) {
                    int id = blockAt(blocks, x, y, z);
                    if (id && faceVisible(id, blockAt(blocks, x, y-1, z), false)) {
                        mask[z*CS+x] = true;
                        idMask[z*CS+x] = id;
                    }
                }
            for (int z = 0; z < CS; z++) {
                for (int x = 0; x < CS; ) {
                    if (!mask[z*CS+x]) { x++; continue; }
                    int id = idMask[z*CS+x];
                    int texId = safeTexId(lib, id, FACE_NY);
                    int w = 1;
                    while (x+w < CS && mask[z*CS+x+w] && idMask[z*CS+x+w] == id) w++;
                    int h = 1;
                    bool ok = true;
                    while (ok && z+h < CS) {
                        for (int dx = 0; dx < w; dx++)
                            if (!mask[(z+h)*CS+x+dx] || idMask[(z+h)*CS+x+dx] != id) { ok=false; break; }
                        if (ok) h++;
                    }
                    emitQuad(dstFor(id),
                        x,   y, z+h,
                        x+w, y, z+h,
                        x+w, y, z,
                        x,   y, z,
                        FACE_NY, texId);
                    for (int dz = 0; dz < h; dz++)
                        for (int dx = 0; dx < w; dx++)
                            mask[(z+dz)*CS+x+dx] = false;
                    x += w;
                }
            }
        }
    }

    // +X faces: block solid, block at x+1 is air. Slice = x, u = z, v = y
    {
        std::array<bool, CS * CH> mask{};
        std::array<int,  CS * CH> idMask{};
        for (int x = 0; x < CS; x++) {
            mask.fill(false);
            for (int y = 0; y < CH; y++)
                for (int z = 0; z < CS; z++) {
                    int id = blockAt(blocks, x, y, z);
                    const bool nMaskPX = (x+1 >= CS) && isSolidWorld(blocks, nb, x+1, y, z);
                    if (id && faceVisible(id, blockAt(blocks, x+1, y, z), nMaskPX)) {
                        mask[y*CS+z] = true;
                        idMask[y*CS+z] = id;
                    }
                }
            for (int y = 0; y < CH; y++) {
                for (int z = 0; z < CS; ) {
                    if (!mask[y*CS+z]) { z++; continue; }
                    int id = idMask[y*CS+z];
                    int texId = safeTexId(lib, id, FACE_PX);
                    int w = 1; // along Z
                    while (z+w < CS && mask[y*CS+z+w] && idMask[y*CS+z+w] == id) w++;
                    int h = 1; // along Y
                    bool ok = true;
                    while (ok && y+h < CH) {
                        for (int dz = 0; dz < w; dz++)
                            if (!mask[(y+h)*CS+z+dz] || idMask[(y+h)*CS+z+dz] != id) { ok=false; break; }
                        if (ok) h++;
                    }
                    emitQuad(dstFor(id),
                        x+1, y,   z,
                        x+1, y,   z+w,
                        x+1, y+h, z+w,
                        x+1, y+h, z,
                        FACE_PX, texId);
                    for (int dy = 0; dy < h; dy++)
                        for (int dz = 0; dz < w; dz++)
                            mask[(y+dy)*CS+z+dz] = false;
                    z += w;
                }
            }
        }
    }

    // -X faces
    {
        std::array<bool, CS * CH> mask{};
        std::array<int,  CS * CH> idMask{};
        for (int x = 0; x < CS; x++) {
            mask.fill(false);
            for (int y = 0; y < CH; y++)
                for (int z = 0; z < CS; z++) {
                    int id = blockAt(blocks, x, y, z);
                    const bool nMaskNX = (x-1 < 0) && isSolidWorld(blocks, nb, x-1, y, z);
                    if (id && faceVisible(id, blockAt(blocks, x-1, y, z), nMaskNX)) {
                        mask[y*CS+z] = true;
                        idMask[y*CS+z] = id;
                    }
                }
            for (int y = 0; y < CH; y++) {
                for (int z = 0; z < CS; ) {
                    if (!mask[y*CS+z]) { z++; continue; }
                    int id = idMask[y*CS+z];
                    int texId = safeTexId(lib, id, FACE_NX);
                    int w = 1;
                    while (z+w < CS && mask[y*CS+z+w] && idMask[y*CS+z+w] == id) w++;
                    int h = 1;
                    bool ok = true;
                    while (ok && y+h < CH) {
                        for (int dz = 0; dz < w; dz++)
                            if (!mask[(y+h)*CS+z+dz] || idMask[(y+h)*CS+z+dz] != id) { ok=false; break; }
                        if (ok) h++;
                    }
                    emitQuad(dstFor(id),
                        x, y,   z+w,
                        x, y,   z,
                        x, y+h, z,
                        x, y+h, z+w,
                        FACE_NX, texId);
                    for (int dy = 0; dy < h; dy++)
                        for (int dz = 0; dz < w; dz++)
                            mask[(y+dy)*CS+z+dz] = false;
                    z += w;
                }
            }
        }
    }

    // +Z faces: block solid, block at z+1 is air. Slice = z, u = x, v = y
    {
        std::array<bool, CS * CH> mask{};
        std::array<int,  CS * CH> idMask{};
        for (int z = 0; z < CS; z++) {
            mask.fill(false);
            for (int y = 0; y < CH; y++)
                for (int x = 0; x < CS; x++) {
                    int id = blockAt(blocks, x, y, z);
                    const bool nMaskPZ = (z+1 >= CS) && isSolidWorld(blocks, nb, x, y, z+1);
                    if (id && faceVisible(id, blockAt(blocks, x, y, z+1), nMaskPZ)) {
                        mask[y*CS+x] = true;
                        idMask[y*CS+x] = id;
                    }
                }
            for (int y = 0; y < CH; y++) {
                for (int x = 0; x < CS; ) {
                    if (!mask[y*CS+x]) { x++; continue; }
                    int id = idMask[y*CS+x];
                    int texId = safeTexId(lib, id, FACE_PZ);
                    int w = 1;
                    while (x+w < CS && mask[y*CS+x+w] && idMask[y*CS+x+w] == id) w++;
                    int h = 1;
                    bool ok = true;
                    while (ok && y+h < CH) {
                        for (int dx = 0; dx < w; dx++)
                            if (!mask[(y+h)*CS+x+dx] || idMask[(y+h)*CS+x+dx] != id) { ok=false; break; }
                        if (ok) h++;
                    }
                    emitQuad(dstFor(id),
                        x+w, y,   z+1,
                        x,   y,   z+1,
                        x,   y+h, z+1,
                        x+w, y+h, z+1,
                        FACE_PZ, texId);
                    for (int dy = 0; dy < h; dy++)
                        for (int dx = 0; dx < w; dx++)
                            mask[(y+dy)*CS+x+dx] = false;
                    x += w;
                }
            }
        }
    }

    // -Z faces
    {
        std::array<bool, CS * CH> mask{};
        std::array<int,  CS * CH> idMask{};
        for (int z = 0; z < CS; z++) {
            mask.fill(false);
            for (int y = 0; y < CH; y++)
                for (int x = 0; x < CS; x++) {
                    int id = blockAt(blocks, x, y, z);
                    const bool nMaskNZ = (z-1 < 0) && isSolidWorld(blocks, nb, x, y, z-1);
                    if (id && faceVisible(id, blockAt(blocks, x, y, z-1), nMaskNZ)) {
                        mask[y*CS+x] = true;
                        idMask[y*CS+x] = id;
                    }
                }
            for (int y = 0; y < CH; y++) {
                for (int x = 0; x < CS; ) {
                    if (!mask[y*CS+x]) { x++; continue; }
                    int id = idMask[y*CS+x];
                    int texId = safeTexId(lib, id, FACE_NZ);
                    int w = 1;
                    while (x+w < CS && mask[y*CS+x+w] && idMask[y*CS+x+w] == id) w++;
                    int h = 1;
                    bool ok = true;
                    while (ok && y+h < CH) {
                        for (int dx = 0; dx < w; dx++)
                            if (!mask[(y+h)*CS+x+dx] || idMask[(y+h)*CS+x+dx] != id) { ok=false; break; }
                        if (ok) h++;
                    }
                    emitQuad(dstFor(id),
                        x,   y,   z,
                        x+w, y,   z,
                        x+w, y+h, z,
                        x,   y+h, z,
                        FACE_NZ, texId);
                    for (int dy = 0; dy < h; dy++)
                        for (int dx = 0; dx < w; dx++)
                            mask[(y+dy)*CS+x+dx] = false;
                    x += w;
                }
            }
        }
    }

    // Transparent-Strom in die Ergebnis-Struktur übernehmen (Pass T).
    out.verticesT = std::move(tOut.vertices);
    out.indicesT  = std::move(tOut.indices);
    return out;
}

ChunkMeshData ChunkMesher::buildMerged(const std::vector<BlockId>& blocks,
                                        const BlockLib& lib,
                                        int mergeN) {
    // Grob nur in X/Z (N×N-Spalten), EXAKT in Y. Die alte N³-Zellen-Variante
    // ("solide, wenn irgendein Block im Würfel solide") rundete jede Oberfläche
    // auf das nächste N-Vielfache AUF: flaches Gelände sprang an jeder LOD-Band-
    // grenze um bis zu N-1 Blöcke — sichtbar als Terrassen-Ringe, die der Kamera
    // folgen, und der LOD-Cross-Fade "flackerte", weil er zwischen verschieden
    // hohen Flächen ditherte. Mit exakter Y-Höhe ist flaches Gelände in JEDEM
    // Band gleich hoch (das Fernband arbeitet seit dem Terrassen-Fix genauso);
    // Überhänge/Inseln bleiben erhalten, nur ihr Umriss wird in X/Z gröber.
    ChunkMeshData out;
    out.lodLevel = 4;

    const int N = mergeN;
    const int C = CS / N; // Grobspalten pro Achse

    // Pass 1 — Belegungsraster: Grobspalte (cx,cz) ist auf Ebene y solide, wenn
    // IRGENDEIN Block im N×N-Fußabdruck solide ist. Repräsentant = erster Fund;
    // auf der Deck-Ebene einer Spalte ist das konstruktionsbedingt ein
    // Oberflächen-Block (nur die höchsten Säulen reichen bis dorthin).
    std::vector<BlockId> cell(static_cast<size_t>(C) * C * CH, 0);
    std::vector<int>     top(static_cast<size_t>(C) * C, 0); // höchstes solides y + 1
    auto ci = [C](int cx, int y, int cz) {
        return (static_cast<size_t>(y) * C + cz) * C + cx;
    };
    for (int cz = 0; cz < C; ++cz)
        for (int cx = 0; cx < C; ++cx)
            for (int y = 0; y < CH; ++y) {
                BlockId id = 0;
                for (int dz = 0; dz < N && !id; ++dz)
                    for (int dx = 0; dx < N && !id; ++dx)
                        id = static_cast<BlockId>(
                            blockAt(blocks, cx * N + dx, y, cz * N + dz));
                if (!id) continue;
                cell[ci(cx, y, cz)] = id;
                top[static_cast<size_t>(cz) * C + cx] = y + 1;
            }

    auto cellAt = [&](int cx, int y, int cz) -> BlockId {
        if (cx < 0 || cx >= C || cz < 0 || cz >= C || y < 0 || y >= CH) return 0;
        return cell[ci(cx, y, cz)];
    };
    // Nachbar-Top für die Materialregel; außerhalb des Chunks unbekannt → eigene
    // Höhe annehmen (flache Fortsetzung). Rand-Flanken sind praktisch immer vom
    // Nachbar-Mesh verdeckt; die Annahme hält ihre sichtbare Restkante im
    // Oberflächen-Material statt sie braun zu färben.
    auto topAt = [&](int cx, int cz, int self) -> int {
        if (cx < 0 || cx >= C || cz < 0 || cz >= C) return self;
        return top[static_cast<size_t>(cz) * C + cx];
    };

    for (int cz = 0; cz < C; ++cz) {
        for (int cx = 0; cx < C; ++cx) {
            const int t = top[static_cast<size_t>(cz) * C + cx];
            if (t <= 0) continue;
            const int x0 = cx * N, x1 = x0 + N;
            const int z0 = cz * N, z1 = z0 + N;

            // Deck-/Bodenflächen auf exaktem y (Kern des Fixes). Corner-
            // Reihenfolgen wortgleich zur alten Variante (Winding CW von außen).
            for (int y = 0; y < t; ++y) {
                const BlockId id = cell[ci(cx, y, cz)];
                if (!id) continue;
                if (!cellAt(cx, y + 1, cz))
                    emitQuad(out, x0,y+1,z0, x1,y+1,z0, x1,y+1,z1, x0,y+1,z1,
                             FACE_PY, safeTexId(lib, id, FACE_PY));
                if (!cellAt(cx, y - 1, cz))
                    emitQuad(out, x0,y,z1, x1,y,z1, x1,y,z0, x0,y,z0,
                             FACE_NY, safeTexId(lib, id, FACE_NY));
            }

            // Flanken: zusammenhängende y-Läufe gleicher Palette als EIN Quad.
            // Materialregel wie buildFar: sanfte Stufen (Kante <= N) tragen das
            // Oberflächen-Material — sonst färben 1-Block-Erd-Fransen das Band
            // bei flachem Blick braun weg vom Nahband —, echte Klippen den
            // ehrlichen Blockwert der jeweiligen Ebene (Erde/Stein).
            const int topTex = safeTexId(lib, cell[ci(cx, t - 1, cz)], FACE_PY);
            struct Dir { int dx, dz, face; };
            const Dir dirs[4] = {{+1, 0, FACE_PX}, {-1, 0, FACE_NX},
                                 {0, +1, FACE_PZ}, {0, -1, FACE_NZ}};
            for (const Dir& dir : dirs) {
                const bool gentle =
                    (t - topAt(cx + dir.dx, cz + dir.dz, t)) <= N;
                int runY = -1, runTex = 0;
                auto flush = [&](int yEnd) {
                    if (runY < 0) return;
                    const int a = runY, b = yEnd;
                    switch (dir.face) {
                    case FACE_PX:
                        emitQuad(out, x1,a,z0, x1,a,z1, x1,b,z1, x1,b,z0, FACE_PX, runTex); break;
                    case FACE_NX:
                        emitQuad(out, x0,a,z1, x0,a,z0, x0,b,z0, x0,b,z1, FACE_NX, runTex); break;
                    case FACE_PZ:
                        emitQuad(out, x1,a,z1, x0,a,z1, x0,b,z1, x1,b,z1, FACE_PZ, runTex); break;
                    default:
                        emitQuad(out, x0,a,z0, x1,a,z0, x1,b,z0, x0,b,z0, FACE_NZ, runTex); break;
                    }
                    runY = -1;
                };
                for (int y = 0; y < t; ++y) {
                    const BlockId id = cell[ci(cx, y, cz)];
                    if (!id || cellAt(cx + dir.dx, y, cz + dir.dz)) {
                        flush(y);
                        continue;
                    }
                    const int tex = gentle ? topTex : safeTexId(lib, id, dir.face);
                    if (runY >= 0 && tex != runTex) flush(y);
                    if (runY < 0) { runY = y; runTex = tex; }
                }
                flush(t);
            }
        }
    }
    return out;
}

ChunkMeshData ChunkMesher::buildFar(int chunkX, int chunkZ, int lod,
                                    const TerrainColumnFn& col, const BlockLib& lib) {
    // Fernband: eine flache Deckfläche pro Zelle auf ceil(maxH/N)*N (exakt die Höhe,
    // die buildMerged aus gefüllten Voxel-Spalten ableiten würde) plus EIN Seiten-Quad
    // je niedrigerem Zellnachbarn (Skirt). Randzellen (+1 Ring) werden über echte
    // Weltkoordinaten gesampelt, dadurch fugenlos zu den Nachbar-Chunks.
    ChunkMeshData out;
    out.lodLevel = lod;

    const int N = std::min(1 << (lod - 3), CS); // Zellgröße: lod4→2, 5→4, 6→8, 7→16
    const int C = CS / N;                       // Zellen pro Achse
    const int baseX = chunkX * CS;
    const int baseZ = chunkZ * CS;

    // Zell-Tops + Repräsentativ-Blöcke (der höchsten Spalte) inkl. 1-Zellen-Rand.
    const int G = C + 2;
    std::vector<int>     tops(static_cast<size_t>(G) * G, 0);
    std::vector<BlockId> topBlk(static_cast<size_t>(G) * G, 0);
    std::vector<BlockId> sideBlk(static_cast<size_t>(G) * G, 0);
    // Nur für Ring-Zellen: konservativ-NIEDRIGE Kantenschätzung (min der 2×2-
    // Sub-Quadranten-Maxima, UNquantisiert). Nachbar-Tiles können eine andere
    // Zellweite haben (lod6↔lod7-Ring, Region-Grenze): die eigene ceil(maxH/N)*N-
    // Schätzung ÜBERschätzt dann deren Kante → Skirts endeten über der echten
    // Oberfläche (durchsichtige Streifen). min-der-Sub-Maxima ist ≤ dem tatsächlich
    // emittierten Top des Nachbarn für JEDE Nachbar-Zellweite; zu tiefe Skirts
    // sind nur verdeckter Overdraw, nie Löcher.
    std::vector<int> skirtFloor(static_cast<size_t>(G) * G, 0);
    auto idx = [G](int gx, int gz) { return static_cast<size_t>(gz + 1) * G + (gx + 1); };

    // Zell-Subsampling: für max-Höhe + Repräsentativ-Material genügen 4×4 Punkte
    // je Zelle statt aller N² Spalten (lod 6: 4×, lod 7: 16× billiger — der
    // Region-/Tile-Build war der teuerste Generierungsposten). Der Schritt teilt
    // N UND die Quadranten-Hälfte, und die Punkte liegen auf dem GLOBALEN
    // S-Raster (Zellursprünge sind N-aligned) → Nachbar-Tiles und Region-Tiles
    // sampeln exakt dieselben Weltpunkte, Nähte bleiben bit-identisch. Features
    // schmaler als S können im Fern-Max untergehen (Zelle minimal niedriger) —
    // Skirts decken das; auf Tile-Distanz ist S=4 << 1 Pixel.
    const int S = std::max(1, N / 4);

    for (int gz = -1; gz <= C; ++gz) {
        for (int gx = -1; gx <= C; ++gx) {
            const bool ring = (gx < 0 || gx >= C || gz < 0 || gz >= C);
            int maxH = 0;
            int sub[4] = {0, 0, 0, 0}; // Spalten-Maxima je (N/2)×(N/2)-Quadrant
            const int half = N / 2;    // N >= 2 für alle Fern-LODs
            BlockId tb = 0, sb = 0;
            const int wx0 = baseX + gx * N;
            const int wz0 = baseZ + gz * N;
            for (int dz = 0; dz < N; dz += S) {
                for (int dx = 0; dx < N; dx += S) {
                    const ColumnSample s = col(wx0 + dx, wz0 + dz);
                    if (s.height > maxH) { maxH = s.height; tb = s.top; sb = s.side; }
                    if (ring) {
                        int& q = sub[(dz >= half ? 2 : 0) + (dx >= half ? 1 : 0)];
                        if (s.height > q) q = s.height;
                    }
                }
            }
            maxH = std::min(maxH, CH);
            // Layer-Distanz-Culling (game.json): top weg → side rückt nach oben
            // (Grund statt Loch); beides weg → Zelle leer. Fern-Tiles bleiben
            // opaque — TRANSPARENT-Blöcke erscheinen hier als opake Flat-Farbe.
            if (tb && lib.blockCulledAt(tb, out.lodLevel)) tb = 0;
            if (sb && lib.blockCulledAt(sb, out.lodLevel)) sb = 0;
            if (!tb) tb = sb;
            if (!tb) maxH = 0;
            // EXAKTE Zell-Höhe (keine ceil(maxH/N)*N-Terrassen mehr): die alte
            // Quantisierung machte aus sanften Hügeln N-Block-Terrassen, deren
            // Wandflächen bei flachem Blick das Fernbild dominierten (sichtbare
            // "Detailstufen" + Grau). Skirts + skirtFloor sichern die Nähte auch
            // mit exakten Höhen; die Naht zum Nahband bleibt lochfrei, weil das
            // Voxel-Nahband nie UNTER der echten Oberfläche endet.
            // AUSNAHME lod-7-Zellen (N == CS): 4er-Raster gegen Fernfeld-
            // Z-Flimmern — Begründung bei FAR_Y_QUANT.
            if (N == CS && maxH > 0)
                maxH = std::min(((maxH + FAR_Y_QUANT / 2) / FAR_Y_QUANT) * FAR_Y_QUANT, CH);
            tops[idx(gx, gz)]    = maxH;
            topBlk[idx(gx, gz)]  = tb;
            sideBlk[idx(gx, gz)] = sb ? sb : tb;
            if (ring) {
                int floorH = !tb ? 0
                    : std::min(std::min(std::min(sub[0], sub[1]), std::min(sub[2], sub[3])), CH);
                // Konservativ-NIEDRIG bleibt konservativ: abrunden, nie aufrunden.
                if (N == CS) floorH = (floorH / FAR_Y_QUANT) * FAR_Y_QUANT;
                skirtFloor[idx(gx, gz)] = floorH;
            }
        }
    }

    for (int gz = 0; gz < C; ++gz) {
        for (int gx = 0; gx < C; ++gx) {
            const int t = tops[idx(gx, gz)];
            if (t <= 0) continue;
            const int x0 = gx * N, x1 = x0 + N;
            const int z0 = gz * N, z1 = z0 + N;
            const BlockId tb = topBlk[idx(gx, gz)];
            const BlockId sb = sideBlk[idx(gx, gz)];

            // Nachbar-Top für Skirt-Entscheid + -Unterkante: Ring-Nachbarn liefern
            // den konservativen skirtFloor (s. o.), Tile-interne das exakte tops.
            auto nbT = [&](int ax, int az) {
                return (ax < 0 || ax >= C || az < 0 || az >= C)
                           ? skirtFloor[idx(ax, az)] : tops[idx(ax, az)];
            };
            // Flanken-Material: sanfte Stufen (Kante <= eine Zellweite) tragen das
            // OBERFLÄCHEN-Material (tb, i. d. R. Gras/Stein) wie die Deckfläche — sonst
            // kippt die Ferne bei flachem Blick ins Erd-Braun, weil dort fast nur
            // Flankenquads sichtbar sind. Nur echte Klippen zeigen Untergrund (sb).
            auto sideTex = [&](int nbTop) {
                return (t - nbTop) <= N ? safeTexId(lib, tb, FACE_PY)
                                        : safeTexId(lib, sb, FACE_PX);
            };

            // Corner-Reihenfolgen wortgleich zu buildMerged (Winding CW von außen).
            emitQuad(out, x0,t,z0, x1,t,z0, x1,t,z1, x0,t,z1, FACE_PY,
                     safeTexId(lib, tb, FACE_PY));

            int nT = nbT(gx + 1, gz);
            if (nT < t) emitQuad(out, x1,nT,z0, x1,nT,z1, x1,t,z1, x1,t,z0, FACE_PX, sideTex(nT));
            nT = nbT(gx - 1, gz);
            if (nT < t) emitQuad(out, x0,nT,z1, x0,nT,z0, x0,t,z0, x0,t,z1, FACE_NX, sideTex(nT));
            nT = nbT(gx, gz + 1);
            if (nT < t) emitQuad(out, x1,nT,z1, x0,nT,z1, x0,t,z1, x1,t,z1, FACE_PZ, sideTex(nT));
            nT = nbT(gx, gz - 1);
            if (nT < t) emitQuad(out, x0,nT,z0, x1,nT,z0, x1,t,z0, x0,t,z0, FACE_NZ, sideTex(nT));
        }
    }

    // Nur die Fern-Meshes gehen durch diesen Mesher; deren Flat-Shader verwendet
    // keine UVs. Zusammenfassen ändert daher auch bei unterschiedlichen Zell-UVs
    // weder Oberfläche noch Materialdarstellung.
    mergeCoplanarQuads(out);

    // Enge Y-Bounds wie in build() (per-Slot-Frustum-Culling im Region-Pfad).
    if (!out.vertices.empty()) {
        int mn = CH * 2, mx = 0;
        for (uint32_t v : out.vertices) {
            int y = static_cast<int>((v >> 17) & 0x1FF);
            if (y < mn) mn = y;
            if (y > mx) mx = y;
        }
        out.minY = mn / 2;
        out.maxY = (mx + 1) / 2;
    }
    return out;
}

ChunkMeshData ChunkMesher::buildFarRegion(int regionX, int regionZ,
                                          const TerrainColumnFn& col, const BlockLib& lib) {
    // Fern-Region (Phase 3): wie buildFar bei lod 7 (Zelle = 16 Blöcke), aber EIN Mesh
    // für die ganze 8×8-Chunk-Region. x/z stehen in ZELL-Einheiten im Vertex (0..8,
    // passt in die 5 Bit des packed-Formats) — der Region-Shader multipliziert mit
    // uCoordScaleXZ=16; y bleibt in Blöcken. Sampling (4er-Subsample) und Höhen
    // (FAR_Y_QUANT-Rundung) sind wortidentisch zu lod-7-Chunk-Tiles → die
    // Migrations-Überlappung ist bit-identisch (kein Z-Fight).
    ChunkMeshData out;
    out.lodLevel = 7;

    constexpr int N  = CS; // Zellgröße 16 Blöcke (lod-7-Semantik)
    constexpr int RC = 8;  // Zellen pro Achse = render::REGION_SIZE_CHUNKS
    const int baseX = regionX * RC * CS;
    const int baseZ = regionZ * RC * CS;

    // Zell-Tops + Repräsentativ-Blöcke inkl. 1-Zellen-Rand (Weltkoordinaten →
    // fugenlos zu Nachbar-Regionen UND zu lod-7-Chunk-Tiles am Zonenrand).
    const int G = RC + 2;
    std::vector<int>     tops(static_cast<size_t>(G) * G, 0);
    std::vector<BlockId> topBlk(static_cast<size_t>(G) * G, 0);
    std::vector<BlockId> sideBlk(static_cast<size_t>(G) * G, 0);
    // Ring-Zellen: konservativ-niedrige Kantenschätzung für Skirts — gleiche
    // Begründung wie in buildFar (Nachbar kann feinere Zellweite haben, z. B.
    // lod-6-Chunk-Tiles am Zonenrand; die eigene ceil-16-Schätzung überschätzt
    // deren Kante → Skirt-Lücken).
    std::vector<int> skirtFloor(static_cast<size_t>(G) * G, 0);
    auto idx = [G](int gx, int gz) { return static_cast<size_t>(gz + 1) * G + (gx + 1); };

    // Zell-Subsampling wie buildFar: 4×4 Punkte je 16er-Zelle auf dem globalen
    // 4er-Raster — identische Weltpunkte wie die lod-7-Chunk-Tiles (beide
    // Zellursprünge sind 16er-aligned) → die Übernahme-Überlappung bleibt
    // bit-identisch. 16× weniger Spalten: der Region-Build war der teuerste
    // Generierungsposten (25 600 densityColumn-Spalten pro Region).
    constexpr int S = N / 4;

    for (int gz = -1; gz <= RC; ++gz) {
        for (int gx = -1; gx <= RC; ++gx) {
            const bool ring = (gx < 0 || gx >= RC || gz < 0 || gz >= RC);
            int maxH = 0;
            int sub[4] = {0, 0, 0, 0}; // Spalten-Maxima je 8×8-Quadrant
            constexpr int half = N / 2;
            BlockId tb = 0, sb = 0;
            const int wx0 = baseX + gx * N;
            const int wz0 = baseZ + gz * N;
            for (int dz = 0; dz < N; dz += S) {
                for (int dx = 0; dx < N; dx += S) {
                    const ColumnSample s = col(wx0 + dx, wz0 + dz);
                    if (s.height > maxH) { maxH = s.height; tb = s.top; sb = s.side; }
                    if (ring) {
                        int& q = sub[(dz >= half ? 2 : 0) + (dx >= half ? 1 : 0)];
                        if (s.height > q) q = s.height;
                    }
                }
            }
            maxH = std::min(maxH, CH);
            // Layer-Distanz-Culling (game.json): top weg → side rückt nach oben
            // (Grund statt Loch); beides weg → Zelle leer. Fern-Tiles bleiben
            // opaque — TRANSPARENT-Blöcke erscheinen hier als opake Flat-Farbe.
            if (tb && lib.blockCulledAt(tb, out.lodLevel)) tb = 0;
            if (sb && lib.blockCulledAt(sb, out.lodLevel)) sb = 0;
            if (!tb) tb = sb;
            if (!tb) maxH = 0;
            // Höhen exakt bis auf das FAR_Y_QUANT-Raster (Fernfeld-Z-Flimmern,
            // s. buildFar) — Rundung UND Sampling wortidentisch zu den lod-7-
            // Chunk-Tiles, sonst wäre die Migrations-Überlappung nicht mehr
            // bit-identisch (Z-Fight genau im Übergabefenster).
            if (maxH > 0)
                maxH = std::min(((maxH + FAR_Y_QUANT / 2) / FAR_Y_QUANT) * FAR_Y_QUANT, CH);
            tops[idx(gx, gz)]    = maxH;
            topBlk[idx(gx, gz)]  = tb;
            sideBlk[idx(gx, gz)] = sb ? sb : tb;
            if (ring) {
                int floorH = !tb ? 0
                    : std::min(std::min(std::min(sub[0], sub[1]), std::min(sub[2], sub[3])), CH);
                floorH = (floorH / FAR_Y_QUANT) * FAR_Y_QUANT; // abrunden: bleibt konservativ
                skirtFloor[idx(gx, gz)] = floorH;
            }
        }
    }

    for (int gz = 0; gz < RC; ++gz) {
        for (int gx = 0; gx < RC; ++gx) {
            const int t = tops[idx(gx, gz)];
            if (t <= 0) continue;
            // Zell-Einheiten: NICHT mit N multiplizieren, das macht der Shader.
            const int x0 = gx, x1 = gx + 1;
            const int z0 = gz, z1 = gz + 1;
            const BlockId tb = topBlk[idx(gx, gz)];
            const BlockId sb = sideBlk[idx(gx, gz)];

            // Ring-Nachbarn → skirtFloor, interne → exaktes tops (wie buildFar).
            auto nbT = [&](int ax, int az) {
                return (ax < 0 || ax >= RC || az < 0 || az >= RC)
                           ? skirtFloor[idx(ax, az)] : tops[idx(ax, az)];
            };
            // Flanken-Material wie buildFar: sanfte Stufen tragen die Oberflächenfarbe
            // (tb), nur hohe Klippen den Untergrund (sb) — hält die Ferne grün statt braun.
            auto sideTex = [&](int nbTop) {
                return (t - nbTop) <= N ? safeTexId(lib, tb, FACE_PY)
                                        : safeTexId(lib, sb, FACE_PX);
            };

            // Corner-Reihenfolgen wortgleich zu buildFar (Winding bleibt unter
            // positiver Skalierung erhalten).
            emitQuad(out, x0,t,z0, x1,t,z0, x1,t,z1, x0,t,z1, FACE_PY,
                     safeTexId(lib, tb, FACE_PY));

            int nT = nbT(gx + 1, gz);
            if (nT < t) emitQuad(out, x1,nT,z0, x1,nT,z1, x1,t,z1, x1,t,z0, FACE_PX, sideTex(nT));
            nT = nbT(gx - 1, gz);
            if (nT < t) emitQuad(out, x0,nT,z1, x0,nT,z0, x0,t,z0, x0,t,z1, FACE_NX, sideTex(nT));
            nT = nbT(gx, gz + 1);
            if (nT < t) emitQuad(out, x1,nT,z1, x0,nT,z1, x0,t,z1, x1,t,z1, FACE_PZ, sideTex(nT));
            nT = nbT(gx, gz - 1);
            if (nT < t) emitQuad(out, x0,nT,z0, x1,nT,z0, x1,t,z0, x0,t,z0, FACE_NZ, sideTex(nT));
        }
    }

    mergeCoplanarQuads(out);

    if (!out.vertices.empty()) {
        int mn = CH * 2, mx = 0;
        for (uint32_t v : out.vertices) {
            int y = static_cast<int>((v >> 17) & 0x1FF);
            if (y < mn) mn = y;
            if (y > mx) mx = y;
        }
        out.minY = mn / 2;
        out.maxY = (mx + 1) / 2;
    }
    return out;
}

// ── Gemeinsamer SPAN-Fernmesher (Chunk-Tile UND Region-Tile) ────────────────
//
// Ersetzt die eine Höhe pro Zelle durch mehrere solide Intervalle. Damit bekommen
// schwebende Strukturen Deck- UND Bodenfläche statt einer Skirt-Säule bis zum Boden.
//
// PARITÄT: Terrain ohne Overhangs liefert genau EINEN Span [0, top) je Spalte; die
// Zell-Vereinigung ist dann [0, maxH], die Skirt-Differenz gegen den Nachbarn ergibt
// exakt [nachbarTop, maxH] — also bit-identisch zur bisherigen Geometrie.
//
// Chunk-Tile und Region-Tile laufen jetzt durch DIESELBE Funktion (vorher zwei
// handgepflegte Kopien): die Bit-Identität der Übernahme-Überlappung ist damit
// strukturell garantiert statt manuell nachgezogen.
ChunkMeshData ChunkMesher::buildFarSpans(int baseX, int baseZ, int N, int C, int lod,
                                         bool cellUnits, bool quantize,
                                         const TerrainColumnSpansFn& col, const BlockLib& lib,
                                         const ColumnEditIndex* edits) {
    ChunkMeshData out;
    out.lodLevel = lod;

    const int G = C + 2;
    auto idx = [G](int gx, int gz) { return static_cast<size_t>(gz + 1) * G + (gx + 1); };

    // Editierte Spalten vorab auf Zellen verteilen: das 4×4-Subsample würde einen
    // dünnen Bau (oft nur wenige Spalten) sonst schlicht übersehen.
    auto floorDiv = [](int a, int b) { return a >= 0 ? a / b : -((-a + b - 1) / b); };
    std::vector<std::vector<int64_t>> cellEdited(static_cast<size_t>(G) * G);
    if (edits) {
        for (const auto& [ck, list] : *edits) {
            const int wx = static_cast<int>(ck >> 32);
            const int wz = static_cast<int>(static_cast<int32_t>(ck & 0xFFFFFFFF));
            const int gx = floorDiv(wx - baseX, N);
            const int gz = floorDiv(wz - baseZ, N);
            if (gx < -1 || gx > C || gz < -1 || gz > C) continue;
            cellEdited[idx(gx, gz)].push_back(ck);
        }
    }

    std::vector<ColumnSpans> cell(static_cast<size_t>(G) * G);
    // Ring-Zellen: konservativ-NIEDRIGE Kantenschätzung (min der 2×2-Sub-Quadranten-
    // Maxima). Begründung unverändert: das Nachbar-Tile kann eine andere Zellweite
    // haben; überschätzte Nachbarkanten ließen Skirts über der echten Oberfläche
    // enden (durchsichtige Streifen). Zu tiefe Skirts sind nur verdeckter Overdraw.
    std::vector<int> skirtFloor(static_cast<size_t>(G) * G, 0);

    const int S    = std::max(1, N / 4); // 4×4-Subsample auf dem globalen Raster
    const int half = N / 2;

    for (int gz = -1; gz <= C; ++gz) {
        for (int gx = -1; gx <= C; ++gx) {
            const bool ring = (gx < 0 || gx >= C || gz < 0 || gz >= C);
            const int wx0 = baseX + gx * N;
            const int wz0 = baseZ + gz * N;

            std::vector<ColumnSpan> raw;
            int sub[4] = {0, 0, 0, 0};
            auto sample = [&](int dx, int dz) {
                const ColumnSpans cs = col(wx0 + dx, wz0 + dz);
                // Für skirtFloor zählt NUR die bodengebundene Höhe (Span mit y0==0).
                // Nähme man das Maximum über alle Spans, höbe eine schwebende Insel
                // die konservative Nachbar-Schätzung an → der Nachbar gälte als
                // "deckt ab", die nötige Flanke entfiele und es entstünde ein Loch.
                // Bei Terrain ohne Overhangs ist das exakt die alte Spaltenhöhe.
                int groundH = 0;
                for (int i = 0; i < cs.count; ++i) {
                    raw.push_back(cs.s[i]);
                    if (cs.s[i].y0 <= 0) groundH = std::max(groundH, cs.s[i].y1);
                }
                if (ring) {
                    int& q = sub[(dz >= half ? 2 : 0) + (dx >= half ? 1 : 0)];
                    if (groundH > q) q = groundH;
                }
            };
            for (int dz = 0; dz < N; dz += S)
                for (int dx = 0; dx < N; dx += S)
                    sample(dx, dz);
            // Editierte Spalten zusätzlich (können zwischen den Rasterpunkten liegen).
            for (int64_t ck : cellEdited[idx(gx, gz)]) {
                const int wx = static_cast<int>(ck >> 32);
                const int wz = static_cast<int>(static_cast<int32_t>(ck & 0xFFFFFFFF));
                sample(wx - wx0, wz - wz0);
            }

            // Vereinigung der Spans (aufsteigend, überlappend/berührend verschmolzen).
            // Union statt Max: nichts darf verschwinden, was irgendeine Spalte belegt.
            std::sort(raw.begin(), raw.end(),
                      [](const ColumnSpan& a, const ColumnSpan& b) { return a.y0 < b.y0; });
            std::vector<ColumnSpan> merged;
            for (const ColumnSpan& sp : raw) {
                if (!merged.empty() && sp.y0 <= merged.back().y1) {
                    if (sp.y1 > merged.back().y1) { // höherer Beitrag stellt das Material
                        merged.back().y1   = sp.y1;
                        merged.back().top  = sp.top;
                        merged.back().side = sp.side;
                    }
                } else {
                    merged.push_back(sp);
                }
            }
            // Auf kMaxColumnSpans deckeln: jeweils die kleinste Lücke schließen.
            // Zusammenfassen macht die Zelle SOLIDER → konservativ, nie ein Loch.
            while (static_cast<int>(merged.size()) > kMaxColumnSpans) {
                size_t bestI = 0;
                int    bestGap = INT_MAX;
                for (size_t i = 0; i + 1 < merged.size(); ++i) {
                    const int gap = merged[i + 1].y0 - merged[i].y1;
                    if (gap < bestGap) { bestGap = gap; bestI = i; }
                }
                merged[bestI].y1   = merged[bestI + 1].y1;
                merged[bestI].top  = merged[bestI + 1].top;
                merged[bestI].side = merged[bestI + 1].side;
                merged.erase(merged.begin() + static_cast<std::ptrdiff_t>(bestI) + 1);
            }

            ColumnSpans& dst = cell[idx(gx, gz)];
            for (const ColumnSpan& sp : merged) {
                BlockId tb = sp.top, sb = sp.side;
                // Layer-Distanz-Culling (game.json): top weg → side rückt nach oben
                // (Grund statt Loch); beides weg → Span entfällt.
                if (tb && lib.blockCulledAt(tb, lod)) tb = 0;
                if (sb && lib.blockCulledAt(sb, lod)) sb = 0;
                if (!tb) tb = sb;
                if (!tb) continue;

                int y0 = std::max(0, sp.y0);
                int y1 = std::min(sp.y1, CH);
                if (quantize) {
                    // Wie bisher: Oberkante aufs FAR_Y_QUANT-Raster runden (Fernfeld-
                    // Z-Flimmern). Unterkante ABrunden → Span nie zu klein (keine Lücke).
                    y1 = std::min(((y1 + FAR_Y_QUANT / 2) / FAR_Y_QUANT) * FAR_Y_QUANT, CH);
                    y0 = (y0 / FAR_Y_QUANT) * FAR_Y_QUANT;
                }
                dst.add(y0, y1, tb, sb);
            }

            if (ring) {
                int floorH = dst.count == 0 ? 0
                    : std::min(std::min(std::min(sub[0], sub[1]), std::min(sub[2], sub[3])), CH);
                if (quantize) floorH = (floorH / FAR_Y_QUANT) * FAR_Y_QUANT; // abrunden bleibt konservativ
                skirtFloor[idx(gx, gz)] = floorH;
            }
        }
    }

    // Deckt der Nachbar diese Höhe ab? Ring-Zellen konservativ nur bis skirtFloor
    // (deren echte Geometrie baut ein anderes Tile), interne ihre echten Spans.
    auto neighbourCovers = [&](int ax, int az, int y) {
        if (ax < 0 || ax >= C || az < 0 || az >= C)
            return y < skirtFloor[idx(ax, az)];
        const ColumnSpans& ns = cell[idx(ax, az)];
        for (int i = 0; i < ns.count; ++i)
            if (y >= ns.s[i].y0 && y < ns.s[i].y1) return true;
        return false;
    };

    for (int gz = 0; gz < C; ++gz) {
        for (int gx = 0; gx < C; ++gx) {
            const ColumnSpans& cs = cell[idx(gx, gz)];
            if (cs.count == 0) continue;
            // Region-Tiles tragen x/z in ZELL-Einheiten (Shader skaliert mit 16),
            // Chunk-Tiles in Blöcken.
            const int x0 = cellUnits ? gx     : gx * N;
            const int x1 = cellUnits ? gx + 1 : gx * N + N;
            const int z0 = cellUnits ? gz     : gz * N;
            const int z1 = cellUnits ? gz + 1 : gz * N + N;

            for (int i = 0; i < cs.count; ++i) {
                const ColumnSpan& sp = cs.s[i];
                const BlockId tb = sp.top, sb = sp.side;

                // Deckfläche (Corner-Reihenfolge wortgleich zu buildMerged).
                emitQuad(out, x0,sp.y1,z0, x1,sp.y1,z0, x1,sp.y1,z1, x0,sp.y1,z1,
                         FACE_PY, safeTexId(lib, tb, FACE_PY));
                // Bodenfläche NUR bei schwebenden Spans (y0 > 0 ⇒ Luft darunter,
                // sonst wären die Spans verschmolzen). Genau das ersetzt die Säule.
                if (sp.y0 > 0)
                    emitQuad(out, x0,sp.y0,z1, x1,sp.y0,z1, x1,sp.y0,z0, x0,sp.y0,z0,
                             FACE_NY, safeTexId(lib, sb, FACE_NY));

                // Flanken: alle Höhenabschnitte des Spans, die der Nachbar NICHT
                // abdeckt. Bei Normal-Terrain (ein Span) ergibt das exakt den
                // bisherigen Skirt von der Nachbarhöhe bis zur eigenen Oberkante.
                struct Side { int ax, az, face; };
                const Side sides[4] = {{gx + 1, gz, FACE_PX}, {gx - 1, gz, FACE_NX},
                                       {gx, gz + 1, FACE_PZ}, {gx, gz - 1, FACE_NZ}};
                for (const Side& sd : sides) {
                    int runStart = -1;
                    for (int y = sp.y0; y <= sp.y1; ++y) {
                        const bool covered = (y >= sp.y1) || neighbourCovers(sd.ax, sd.az, y);
                        if (!covered) { if (runStart < 0) runStart = y; continue; }
                        if (runStart < 0) continue;
                        const int a = runStart, b = y;
                        runStart = -1;
                        // Flanken-Material wie bisher: sanfte Stufen tragen die
                        // Oberflächenfarbe, nur hohe Klippen den Untergrund.
                        const int tex = (sp.y1 - a) <= N ? safeTexId(lib, tb, FACE_PY)
                                                         : safeTexId(lib, sb, FACE_PX);
                        switch (sd.face) {
                            case FACE_PX: emitQuad(out, x1,a,z0, x1,a,z1, x1,b,z1, x1,b,z0,
                                                   FACE_PX, tex); break;
                            case FACE_NX: emitQuad(out, x0,a,z1, x0,a,z0, x0,b,z0, x0,b,z1,
                                                   FACE_NX, tex); break;
                            case FACE_PZ: emitQuad(out, x1,a,z1, x0,a,z1, x0,b,z1, x1,b,z1,
                                                   FACE_PZ, tex); break;
                            default:      emitQuad(out, x0,a,z0, x1,a,z0, x1,b,z0, x0,b,z0,
                                                   FACE_NZ, tex); break;
                        }
                    }
                }
            }
        }
    }

    // Enge Y-Bounds wie in build() (per-Slot-Frustum-Culling im Region-Pfad).
    mergeCoplanarQuads(out);
    if (!out.vertices.empty()) {
        int mn = CH * 2, mx = 0;
        for (uint32_t v : out.vertices) {
            int y = static_cast<int>((v >> 17) & 0x1FF);
            if (y < mn) mn = y;
            if (y > mx) mx = y;
        }
        out.minY = mn / 2;
        out.maxY = (mx + 1) / 2;
    }
    return out;
}

// Dichte-Adapter (Density-Pyramide): laufen jetzt über den gemeinsamen Span-Mesher.
// Sampling-Raster, Ring, Skirt-Regeln und FAR_Y_QUANT-Rundung bleiben identisch —
// nur liefert densityColumnSpans mehrere Intervalle statt einer Höhe, sodass
// schwebende Strukturen nicht mehr zur Säule kollabieren.
namespace {
// Spaltenfunktion mit Edit-Overlay: unveränderte Spalten nehmen den schnellen
// Dichte-Pfad, nur editierte werden nachbearbeitet.
TerrainColumnSpansFn makeSpanSampler(const TerrainDensityFn& fn, int step,
                                     const ColumnEditIndex* edits) {
    return [&fn, step, edits](int wx, int wz) {
        ColumnSpans base = densityColumnSpans(fn, wx, wz, step);
        if (!edits) return base;
        auto it = edits->find(columnKey(wx, wz));
        if (it == edits->end()) return base;
        return applyColumnEdits(base, it->second);
    };
}
} // namespace

ChunkMeshData ChunkMesher::buildFar(int chunkX, int chunkZ, int lod,
                                    const TerrainDensityFn& fn, const BlockLib& lib,
                                    const ColumnEditIndex* edits) {
    const int N = std::min(1 << (lod - 3), CS); // Zellgröße: lod4→2, 5→4, 6→8, 7→16
    const TerrainColumnSpansFn col = makeSpanSampler(fn, N, edits);
    // Quantisierung nur bei lod-7-Zellweite — exakt die bisherige Bedingung (N == CS).
    return buildFarSpans(chunkX * CS, chunkZ * CS, N, CS / N, lod,
                         /*cellUnits=*/false, /*quantize=*/(N == CS), col, lib, edits);
}

ChunkMeshData ChunkMesher::buildFarRegion(int regionX, int regionZ,
                                          const TerrainDensityFn& fn, const BlockLib& lib,
                                          const ColumnEditIndex* edits) {
    constexpr int RC = 8; // Zellen pro Achse = render::REGION_SIZE_CHUNKS
    const TerrainColumnSpansFn col = makeSpanSampler(fn, CS, edits); // lod-7-Semantik
    return buildFarSpans(regionX * RC * CS, regionZ * RC * CS, CS, RC, 7,
                         /*cellUnits=*/true, /*quantize=*/true, col, lib, edits);
}

ChunkMeshData ChunkMesher::buildSilhouette(const std::vector<BlockId>& blocks,
                                            const BlockLib& lib) {
    // Find actual height of chunk for tighter silhouette
    int maxY = 0;
    for (int y = CH-1; y >= 0; y--) {
        bool found = false;
        for (int z = 0; z < CS && !found; z++)
            for (int x = 0; x < CS && !found; x++)
                if (blockAt(blocks,x,y,z)) { maxY = y+1; found = true; }
        if (found) break;
    }
    if (maxY == 0) return ChunkMeshData{};

    // Pick a representative texId from block 1 (or 0 fallback)
    int repId = 0;
    for (int i = 0; i < (int)blocks.size(); i++)
        if (blocks[i]) { repId = blocks[i]; break; }
    int texTop  = (repId ? lib.getBlockDef(repId).textureID[FACE_PY] : 0) & 0x3F;
    int texSide = (repId ? lib.getBlockDef(repId).textureID[FACE_PX] : 0) & 0x3F;

    ChunkMeshData out;
    out.lodLevel = 7;
    emitQuad(out, 0,maxY,0,  CS,maxY,0,  CS,maxY,CS, 0,maxY,CS, FACE_PY, texTop);
    emitQuad(out, 0,0,CS,  CS,0,CS,  CS,0,0,   0,0,0,  FACE_NY, texTop);
    emitQuad(out, CS,0,0, CS,0,CS, CS,maxY,CS, CS,maxY,0, FACE_PX, texSide);
    emitQuad(out, 0,0,CS, 0,0,0,   0,maxY,0,  0,maxY,CS, FACE_NX, texSide);
    emitQuad(out, CS,0,CS, 0,0,CS, 0,maxY,CS, CS,maxY,CS, FACE_PZ, texSide);
    emitQuad(out, 0,0,0, CS,0,0, CS,maxY,0, 0,maxY,0, FACE_NZ, texSide);
    return out;
}

ChunkMeshData ChunkMesher::buildPoints(const std::vector<BlockId>& blocks,
                                        const BlockLib& lib,
                                        const NeighborMasks& nb) {
    // One point per solid surface block (a solid block with at least one air
    // neighbour). No indices — drawn via glDrawArrays(GL_POINTS). Buried blocks
    // are skipped, so the volume interior costs nothing.
    ChunkMeshData out;
    for (int y = 0; y < CH; y++)
        for (int z = 0; z < CS; z++)
            for (int x = 0; x < CS; x++) {
                int id = blockAt(blocks, x, y, z);
                if (!isSolid(id)) continue;
                bool surface =
                    !isSolidWorld(blocks, nb, x+1, y, z) || !isSolidWorld(blocks, nb, x-1, y, z) ||
                    !isSolidWorld(blocks, nb, x, y+1, z) || !isSolidWorld(blocks, nb, x, y-1, z) ||
                    !isSolidWorld(blocks, nb, x, y, z+1) || !isSolidWorld(blocks, nb, x, y, z-1);
                if (!surface) continue;
                out.vertices.push_back(packVertex(x * 2, y * 2, z * 2,
                                                  FACE_PY, safeTexId(lib, id, FACE_PY)));
            }
    return out;
}
