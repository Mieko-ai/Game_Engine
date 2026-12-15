#include "ChunkMesher.h"
#include "Chunk.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <tuple>
#include <unordered_map>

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
static const int CH  = CHUNK_HEIGHT; // 255
static constexpr uint16_t kNoMorph = 0xFFFFu;
static constexpr int kMorphYQuarterMax = 1023;

// Morph targets need finer precision than the packed mesh's half-block source
// coordinates: adaptive far-LOD triangles can evaluate a parent plane at
// quarter-cell offsets. Keep the GPU stream compact while storing quarter blocks.
static uint16_t encodeMorphYFromHalfUnits(int y2) {
    return static_cast<uint16_t>(std::clamp(y2 * 2, 0, kMorphYQuarterMax));
}

static uint16_t encodeMorphYFromBlocks(float y) {
    return static_cast<uint16_t>(std::clamp(
        static_cast<int>(std::lround(y * 4.0f)), 0, kMorphYQuarterMax));
}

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
static const int FACE_ADAPTIVE_TOP = 6; // +Y-Facette mit geometrischer Beleuchtung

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

static void buildMergedMorphTargets(ChunkMeshData& mesh,
                                    const std::vector<BlockId>& blocks,
                                    const BlockLib& lib,
                                    int sourceCellSize,
                                    int parentCellSize,
                                    int parentLod);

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
    // LOD 4 is the first flat-color band, and the fragment shader already fades
    // LOD 3 textures to that palette at exactly this boundary. Keep the same
    // voxel geometry for both bands so the color transition cannot also change
    // the terrain silhouette; geometric merging starts at LOD 5.
    const int geometryLod = lod == 4 ? 3 : lod;

    // Layer-Distanz-Culling (game.json maxDistanceChunks): Blöcke, deren Render-
    // Layer ab diesem LOD unsichtbar ist, wie Luft behandeln — EINE gefilterte
    // Kopie statt Sonderfällen in allen Meshern.
    // ACHTUNG, das ist KEIN Sonderfall: cullFromLod wird aus maxDistanceChunks auf
    // den Start des nächsten LOD-Bands gesnappt, CUTOUT(12) landet damit bei LOD 1
    // — der Zweig greift also bei JEDEM Build ab LOD 1, d. h. für die große
    // Mehrheit aller Chunks. Zwei verhaltensgleiche Änderungen:
    //   1. Der Scratch-Puffer lebt thread_local weiter. Vorher war das pro Build
    //      eine 64-KiB-Allokation samt Freigabe, auf 6 Worker-Threads parallel
    //      (genau die Allokations-Last, wegen der Loaderloop::init die Worker-Zahl
    //      deckelt). assign() behält die Kapazität bei.
    //   2. Die Layer-Abfrage wird in eine 256-Byte-Tabelle vorgezogen. blockCulledAt
    //      kostet pro Aufruf zwei Array-Indirektionen (blocks_[id].renderLayer →
    //      layerCullFromLod_[layer]) plus Bounds-Checks; als Tabelle ist es ein
    //      L1-Lookup, und die Schleife wird vektorisierbar.
    const std::vector<BlockId>* src = &blocks;
    if (lib.anyLayerCulledAt(lod)) {
        thread_local std::vector<BlockId> filtered;
        std::array<bool, 256> culled{};            // Index 0 (Luft) bleibt false
        const int idCount = std::min(lib.blockCount(), 256);
        for (int id = 1; id < idCount; ++id)
            culled[static_cast<std::size_t>(id)] = lib.blockCulledAt(id, lod);
        filtered.assign(blocks.begin(), blocks.end());
        for (BlockId& id : filtered)
            if (culled[id]) id = 0;
        src = &filtered;
    }

    // Sub-Block-Formen nur im feinsten Band meshen (s. setVolumeMaxLod). Der
    // Scan läuft dank Short-Circuit nur dort, wo buildVolume überhaupt in Frage
    // kommt — für die große Mehrheit der Chunks (LOD 2+) entfällt er ganz.
    auto hasPartialVolume = [&] {
        // Ohne Block_Data-Snapshot liefert volumeAt konstant DEFAULT_BLOCK_VOLUME.
        // Ist das der Vollblock, kann die Bedingung unten für KEINEN Index zutreffen
        // — der 65k-Scan hat dasselbe Ergebnis nur teurer ermittelt. Greift bei jedem
        // Rebuild eines Chunks ohne Teilblöcke. Die if-constexpr-Klammer hält die
        // Abkürzung an die Gleichheit der beiden Konstanten gebunden: ändert sich
        // Block_Data{}.blockVolume, fällt sie automatisch weg.
        if constexpr (DEFAULT_BLOCK_VOLUME == FULL_BLOCK_VOLUME) {
            if (!blockData || blockData->empty()) return false;
        }
        for (std::size_t i = 0; i < src->size(); ++i)
            if ((*src)[i] != Air && volumeAt(blockData, i) != FULL_BLOCK_VOLUME)
                return true;
        return false;
    };
    const bool wantVolume = geometryLod <= volumeMaxLod_ && hasPartialVolume();


    ChunkMeshData d;
    if      (lod >= CHUNK_POINT_LOD) d = buildPoints(*src, lib, nb);
    else if (lod >= 7)               d = buildSilhouette(*src, lib);
    else if (lod == 4) {
        if (wantVolume) d = buildVolume(*src, blockData, lib, nb);
        else {
            d = buildGreedy(*src, lib, true, nb, 4);
            buildMergedMorphTargets(d, *src, lib, 1, 4, 5);
        }
    }
    else if (lod == 5) {
        d = buildMerged(*src, lib, 4);
        buildMergedMorphTargets(d, *src, lib, 4, 8, 6);
    }
    else if (lod >= 4)               d = buildMerged(*src, lib, 1 << (lod - 3));
    else if (wantVolume)             d = buildVolume(*src, blockData, lib, nb);
    else {
        // Rand-Overlay nur im texturierten Nahband (LOD 0..3). Ab LOD 4 zeichnet
        // der Shader ohnehin Flat-Farben, und der Rand wuerde dort nur Quads
        // aufbrechen. Das ganze Band statt nur LOD 0, damit die Kontur beim
        // LOD-Wechsel innerhalb des Nahbands nicht aufpoppt.
        const bool wantEdges = lib.anyOverlay() && lod <= CHUNK_TEXTURE_MAX_LOD;
        d = buildGreedy(*src, lib, lod >= 1, nb, 0, wantEdges);
    }
    d.lodLevel = lod; // exact requested lod drives render style/primitive in drawChunks


    // Tight vertical bounds from the packed vertices (y2 = bits 25..17). One scan
    // covers every LOD path; left at defaults for an empty mesh.
    if (!d.vertices.empty()) {
        int mn = CH * 4, mx = 0;
        for (size_t i = 0; i < d.vertices.size(); ++i) {
            const uint32_t v = d.vertices[i];
            int y = static_cast<int>((v >> 17) & 0x1FF) * 2;
            if (y < mn) mn = y;
            if (y > mx) mx = y;
            if (i < d.morphY2.size() && d.morphY2[i] != kNoMorph) {
                const int targetY = static_cast<int>(d.morphY2[i]);
                if (targetY < mn) mn = targetY;
                if (targetY > mx) mx = targetY;
            }
        }
        d.minY = mn / 4;
        d.maxY = (mx + 3) / 4;
    }
    if (!d.verticesT.empty()) {
        int mn = CH * 4, mx = 0;
        for (size_t i = 0; i < d.verticesT.size(); ++i) {
            const uint32_t v = d.verticesT[i];
            int y = static_cast<int>((v >> 17) & 0x1FF) * 2;
            if (y < mn) mn = y;
            if (y > mx) mx = y;
            if (i < d.morphY2T.size() && d.morphY2T[i] != kNoMorph) {
                const int targetY = static_cast<int>(d.morphY2T[i]);
                if (targetY < mn) mn = targetY;
                if (targetY > mx) mx = targetY;
            }
        }
        d.minYT = mn / 4;
        d.maxYT = (mx + 3) / 4;
    }
    return d;
}

// Helper: emit one quad into out, updating vertexBase
// edge: Kantenmaske fuers Rand-Overlay (s. ChunkEdgeMask) oder -1 = dieser Mesh
// fuehrt keinen Kanten-Strom. Entweder ALLE Quads eines Meshes geben eine Maske
// mit oder keines - sonst laeuft edgeMask gegen vertices aus dem Takt.
static void emitQuad(ChunkMeshData& out,
                     int x0, int y0, int z0,
                     int x1, int y1, int z1,
                     int x2, int y2, int z2,
                     int x3, int y3, int z3,
                     int face, int texId, int edge = -1)
{
    uint32_t base = static_cast<uint32_t>(out.vertices.size());
    out.vertices.push_back(packVertex(x0 * 2, y0 * 2, z0 * 2, face, texId));
    out.vertices.push_back(packVertex(x1 * 2, y1 * 2, z1 * 2, face, texId));
    out.vertices.push_back(packVertex(x2 * 2, y2 * 2, z2 * 2, face, texId));
    out.vertices.push_back(packVertex(x3 * 2, y3 * 2, z3 * 2, face, texId));
    if (edge >= 0) out.edgeMask.insert(out.edgeMask.end(), 4,
                                       static_cast<uint8_t>(edge));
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
}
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
                                        const NeighborMasks& nb,
                                        int horizontalMorphGrid,
                                        bool wantEdges) {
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
    auto mergeStop = [&](int start) {
        if (horizontalMorphGrid <= 0) return CS;
        return std::min(CS, (start / horizontalMorphGrid + 1) * horizontalMorphGrid);
    };

    // ── Rand-Overlay: Kantenmaske pro Flaechenzelle ─────────────────────────
    // Ein Rand wird gezeichnet, wo die Flaeche ENDET. Sie geht weiter, wenn die
    // Nachbarzelle in der Ebene denselben Blocktyp hat UND deren Flaeche in
    // Normalenrichtung ebenfalls frei liegt. Gleicher Blocktyp ist Absicht:
    // Materialgrenzen behalten ihre Kontur.

    // Block-ID an einer chunk-lokalen Koordinate. Genau einen Schritt ueber die
    // ±X/±Z-Grenze aus den Nachbar-ID-Ebenen (nur befuellt, wenn die Welt
    // Overlays benutzt), Ecken und alles weiter draussen = Luft.
    auto idWorld = [&](int x, int y, int z) -> int {
        if (y < 0 || y >= CH) return 0;
        if (x >= 0 && x < CS && z >= 0 && z < CS)
            return blocks[y * CS * CS + z * CS + x];
        if (x == CS && z >= 0 && z < CS) return nb.idPX.empty() ? 0 : nb.idPX[y * CS + z];
        if (x == -1 && z >= 0 && z < CS) return nb.idNX.empty() ? 0 : nb.idNX[y * CS + z];
        if (z == CS && x >= 0 && x < CS) return nb.idPZ.empty() ? 0 : nb.idPZ[y * CS + x];
        if (z == -1 && x >= 0 && x < CS) return nb.idNZ.empty() ? 0 : nb.idNZ[y * CS + x];
        return 0;
    };

    // Setzt sich die Flaeche mit Normale (nx,ny,nz) in die Nachbarzelle fort?
    auto surfaceContinues = [&](int id, int lx, int ly, int lz,
                                int nx, int ny, int nz) -> bool {
        if (idWorld(lx, ly, lz) != id) return false;
        const int fx = lx + nx, fy = ly + ny, fz = lz + nz;
        const bool inside = fx >= 0 && fx < CS && fz >= 0 && fz < CS;
        // Innerhalb des Chunks kennt der Mesher die echte Nachbar-ID und kann
        // dieselbe Sichtbarkeitsregel anwenden wie beim Face-Culling; ueber der
        // Grenze bleibt nur die Soliditaetsmaske.
        return inside ? faceVisible(id, blockAt(blocks, fx, fy, fz), false)
                      : faceVisible(id, 0, isSolidWorld(blocks, nb, fx, fy, fz));
    };

    // (u*) und (v*) sind die In-Plane-Achsen der Flaeche, passend zur
    // vUV-Zuweisung im Vertex-Shader; (n*) ist die Flaechennormale.
    auto edgeMaskAt = [&](int id, int x, int y, int z,
                          int ux, int uy, int uz,
                          int vx, int vy, int vz,
                          int nx, int ny, int nz) -> uint8_t {
        uint8_t e = 0;
        if (!surfaceContinues(id, x - ux, y - uy, z - uz, nx, ny, nz)) e |= EDGE_NEG_U;
        if (!surfaceContinues(id, x + ux, y + uy, z + uz, nx, ny, nz)) e |= EDGE_POS_U;
        if (!surfaceContinues(id, x - vx, y - vy, z - vz, nx, ny, nz)) e |= EDGE_NEG_V;
        if (!surfaceContinues(id, x + vx, y + vy, z + vz, nx, ny, nz)) e |= EDGE_POS_V;
        return e;
    };
    // -1 = kein Kanten-Strom (s. emitQuad). Die edge-Arrays bleiben dann auf 0,
    // die Merge-Vergleiche darauf sind damit immer wahr -> Verhalten wie frueher.
    const int edgeTag = wantEdges ? 0 : -1;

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
        std::array<uint8_t, CS * CS> edge{}; // Rand-Overlay, 0 wenn abgeschaltet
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
            // Kantenmaske VOR dem Merge, der raeumt mask[] naemlich leer.
            if (wantEdges)
                for (int z = 0; z < CS; z++)
                    for (int x = 0; x < CS; x++)
                        if (mask[z*CS+x])
                            edge[z*CS+x] = edgeMaskAt(idMask[z*CS+x], x, y, z,
                                                      1,0,0,  0,0,1,  0,1,0);
            for (int z = 0; z < CS; z++) {
                for (int x = 0; x < CS; ) {
                    if (!mask[z*CS+x]) { x++; continue; }
                    int id = idMask[z*CS+x];
                    const uint8_t e = edge[z*CS+x];
                    int texId = safeTexId(lib, id, FACE_PY);
                    int w = 1;
                    const int xStop = mergeStop(x);
                    while (x+w < xStop && mask[z*CS+x+w] && idMask[z*CS+x+w] == id
                           && edge[z*CS+x+w] == e) w++;
                    int h = 1;
                    bool ok = true;
                    const int zStop = mergeStop(z);
                    while (ok && z+h < zStop) {
                        for (int dx = 0; dx < w; dx++)
                            if (!mask[(z+h)*CS+x+dx] || idMask[(z+h)*CS+x+dx] != id
                                || edge[(z+h)*CS+x+dx] != e) { ok=false; break; }
                        if (ok) h++;
                    }
                    // top face winding: CCW from above
                    emitQuad(dstFor(id),
                        x,   y+1, z,
                        x+w, y+1, z,
                        x+w, y+1, z+h,
                        x,   y+1, z+h,
                        FACE_PY, texId, edgeTag | e);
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
        std::array<uint8_t, CS * CS> edge{};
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
            if (wantEdges)
                for (int z = 0; z < CS; z++)
                    for (int x = 0; x < CS; x++)
                        if (mask[z*CS+x])
                            edge[z*CS+x] = edgeMaskAt(idMask[z*CS+x], x, y, z,
                                                      1,0,0,  0,0,1,  0,-1,0);
            for (int z = 0; z < CS; z++) {
                for (int x = 0; x < CS; ) {
                    if (!mask[z*CS+x]) { x++; continue; }
                    int id = idMask[z*CS+x];
                    const uint8_t e = edge[z*CS+x];
                    int texId = safeTexId(lib, id, FACE_NY);
                    int w = 1;
                    while (x+w < CS && mask[z*CS+x+w] && idMask[z*CS+x+w] == id
                           && edge[z*CS+x+w] == e) w++;
                    int h = 1;

                    bool ok = true;
                    while (ok && z+h < CS) {
                        for (int dx = 0; dx < w; dx++)
                            if (!mask[(z+h)*CS+x+dx] || idMask[(z+h)*CS+x+dx] != id
                                || edge[(z+h)*CS+x+dx] != e) { ok=false; break; }
                        if (ok) h++;
                    }
                    emitQuad(dstFor(id),
                        x,   y, z+h,
                        x+w, y, z+h,
                        x+w, y, z,
                        x,   y, z,
                        FACE_NY, texId, edgeTag | e);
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
        std::array<uint8_t, CS * CH> edge{};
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
            if (wantEdges)
                for (int y = 0; y < CH; y++)
                    for (int z = 0; z < CS; z++)
                        if (mask[y*CS+z])
                            edge[y*CS+z] = edgeMaskAt(idMask[y*CS+z], x, y, z,
                                                      0,0,1,  0,1,0,  1,0,0);
            for (int y = 0; y < CH; y++) {
                for (int z = 0; z < CS; ) {
                    if (!mask[y*CS+z]) { z++; continue; }
                    int id = idMask[y*CS+z];
                    const uint8_t e = edge[y*CS+z];
                    int texId = safeTexId(lib, id, FACE_PX);
                    int w = 1; // along Z
                    const int zStop = mergeStop(z);
                    while (z+w < zStop && mask[y*CS+z+w] && idMask[y*CS+z+w] == id
                           && edge[y*CS+z+w] == e) w++;
                    int h = 1; // along Y
                    bool ok = true;
                    while (ok && y+h < CH) {
                        for (int dz = 0; dz < w; dz++)
                            if (!mask[(y+h)*CS+z+dz] || idMask[(y+h)*CS+z+dz] != id
                                || edge[(y+h)*CS+z+dz] != e) { ok=false; break; }
                        if (ok) h++;
                    }
                    emitQuad(dstFor(id),
                        x+1, y,   z,
                        x+1, y,   z+w,
                        x+1, y+h, z+w,
                        x+1, y+h, z,
                        FACE_PX, texId, edgeTag | e);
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
        std::array<uint8_t, CS * CH> edge{};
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
            if (wantEdges)
                for (int y = 0; y < CH; y++)
                    for (int z = 0; z < CS; z++)
                        if (mask[y*CS+z])
                            edge[y*CS+z] = edgeMaskAt(idMask[y*CS+z], x, y, z,
                                                      0,0,1,  0,1,0,  -1,0,0);
            for (int y = 0; y < CH; y++) {
                for (int z = 0; z < CS; ) {
                    if (!mask[y*CS+z]) { z++; continue; }
                    int id = idMask[y*CS+z];
                    const uint8_t e = edge[y*CS+z];
                    int texId = safeTexId(lib, id, FACE_NX);
                    int w = 1;
                    const int zStop = mergeStop(z);
                    while (z+w < zStop && mask[y*CS+z+w] && idMask[y*CS+z+w] == id
                           && edge[y*CS+z+w] == e) w++;
                    int h = 1;
                    bool ok = true;
                    while (ok && y+h < CH) {
                        for (int dz = 0; dz < w; dz++)
                            if (!mask[(y+h)*CS+z+dz] || idMask[(y+h)*CS+z+dz] != id
                                || edge[(y+h)*CS+z+dz] != e) { ok=false; break; }
                        if (ok) h++;
                    }
                    emitQuad(dstFor(id),
                        x, y,   z+w,
                        x, y,   z,
                        x, y+h, z,
                        x, y+h, z+w,
                        FACE_NX, texId, edgeTag | e);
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
        std::array<uint8_t, CS * CH> edge{};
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
            if (wantEdges)
                for (int y = 0; y < CH; y++)
                    for (int x = 0; x < CS; x++)
                        if (mask[y*CS+x])
                            edge[y*CS+x] = edgeMaskAt(idMask[y*CS+x], x, y, z,
                                                      1,0,0,  0,1,0,  0,0,1);
            for (int y = 0; y < CH; y++) {
                for (int x = 0; x < CS; ) {
                    if (!mask[y*CS+x]) { x++; continue; }
                    int id = idMask[y*CS+x];
                    const uint8_t e = edge[y*CS+x];
                    int texId = safeTexId(lib, id, FACE_PZ);
                    int w = 1;
                    const int xStop = mergeStop(x);
                    while (x+w < xStop && mask[y*CS+x+w] && idMask[y*CS+x+w] == id
                           && edge[y*CS+x+w] == e) w++;
                    int h = 1;
                    bool ok = true;
                    while (ok && y+h < CH) {
                        for (int dx = 0; dx < w; dx++)
                            if (!mask[(y+h)*CS+x+dx] || idMask[(y+h)*CS+x+dx] != id
                                || edge[(y+h)*CS+x+dx] != e) { ok=false; break; }
                        if (ok) h++;
                    }
                    emitQuad(dstFor(id),
                        x+w, y,   z+1,
                        x,   y,   z+1,
                        x,   y+h, z+1,
                        x+w, y+h, z+1,
                        FACE_PZ, texId, edgeTag | e);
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
        std::array<uint8_t, CS * CH> edge{};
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
            if (wantEdges)
                for (int y = 0; y < CH; y++)
                    for (int x = 0; x < CS; x++)
                        if (mask[y*CS+x])
                            edge[y*CS+x] = edgeMaskAt(idMask[y*CS+x], x, y, z,
                                                      1,0,0,  0,1,0,  0,0,-1);
            for (int y = 0; y < CH; y++) {
                for (int x = 0; x < CS; ) {
                    if (!mask[y*CS+x]) { x++; continue; }
                    int id = idMask[y*CS+x];
                    const uint8_t e = edge[y*CS+x];
                    int texId = safeTexId(lib, id, FACE_NZ);
                    int w = 1;
                    const int xStop = mergeStop(x);
                    while (x+w < xStop && mask[y*CS+x+w] && idMask[y*CS+x+w] == id
                           && edge[y*CS+x+w] == e) w++;
                    int h = 1;
                    bool ok = true;
                    while (ok && y+h < CH) {
                        for (int dx = 0; dx < w; dx++)
                            if (!mask[(y+h)*CS+x+dx] || idMask[(y+h)*CS+x+dx] != id
                                || edge[(y+h)*CS+x+dx] != e) { ok=false; break; }
                        if (ok) h++;
                    }
                    emitQuad(dstFor(id),
                        x,   y,   z,
                        x+w, y,   z,
                        x+w, y+h, z,
                        x,   y+h, z,
                        FACE_NZ, texId, edgeTag | e);
                    for (int dy = 0; dy < h; dy++)
                        for (int dx = 0; dx < w; dx++)
                            mask[(y+dy)*CS+x+dx] = false;
                    x += w;
                }
            }
        }
    }

    // Transparent-Strom in die Ergebnis-Struktur übernehmen (Pass T).
    out.verticesT  = std::move(tOut.vertices);
    out.indicesT   = std::move(tOut.indices);
    out.edgeMaskT  = std::move(tOut.edgeMask);
    return out;
}

static void buildMergedMorphTargets(ChunkMeshData& mesh,
                                    const std::vector<BlockId>& blocks,
                                    const BlockLib& lib,
                                    int sourceCellSize,
                                    int parentCellSize,
                                    int parentLod) {
    if (sourceCellSize <= 0 || parentCellSize <= 0 ||
        parentCellSize % sourceCellSize != 0 || CS % parentCellSize != 0)
        return;

    const int parentCellHalf = parentCellSize * 2;
    const int childCellsPerParent = parentCellSize / sourceCellSize;
    const int childCellCount = childCellsPerParent * childCellsPerParent;
    const int cellsPerAxis = CS / parentCellSize;
    const int cellCount = cellsPerAxis * cellsPerAxis;
    struct ParentCell {
        bool groundedSingleSpan = false;
        bool safeToMorph = false;
        int targetY2 = 0;
        std::array<int, 16> childTopY2{};
        int childTopCount = 0;
    };
    std::vector<ParentCell> cells(static_cast<size_t>(cellCount));
    auto cellIndex = [cellsPerAxis](int cx, int cz) {
        return static_cast<size_t>(cz * cellsPerAxis + cx);
    };
    auto blockAtLocal = [](const std::vector<BlockId>& source, int x, int y, int z) {
        if (x < 0 || x >= CS || y < 0 || y >= CH || z < 0 || z >= CS) return 0;
        const size_t i = static_cast<size_t>(y * CS * CS + z * CS + x);
        return i < source.size() ? static_cast<int>(source[i]) : 0;
    };
    auto halfCoordCell = [parentCellHalf](int value) {
        return value >= 0 && value < CS * 2 ? value / parentCellHalf : -1;
    };

    // A parent cell is morphable only when every source column is one continuous
    // grounded run and layer culling leaves its occupancy unchanged at parentLod.
    // This covers both greedy LOD 4→merged LOD 5 and merged LOD 5→LOD 6. Islands,
    // caves, coast cells, and filtered blocks keep the sentinel because their
    // source and parent surfaces do not have matching topology.
    std::vector<BlockId> parentBlocks = blocks;
    if (lib.anyLayerCulledAt(parentLod)) {
        for (BlockId& id : parentBlocks)
            if (id && lib.blockCulledAt(id, parentLod)) id = 0;
    }
    for (int cz = 0; cz < cellsPerAxis; ++cz) {
        for (int cx = 0; cx < cellsPerAxis; ++cx) {
            ParentCell& cell = cells[cellIndex(cx, cz)];
            bool allColumnsGrounded = true;
            bool sameLodOccupancy = true;
            int topY = 0;
            for (int childZ = 0; childZ < childCellsPerParent; ++childZ) {
                for (int childX = 0; childX < childCellsPerParent; ++childX) {
                    int childTop = 0;
                    for (int dz = 0; dz < sourceCellSize; ++dz) {
                        for (int dx = 0; dx < sourceCellSize; ++dx) {
                            const int x = cx * parentCellSize + childX * sourceCellSize + dx;
                            const int z = cz * parentCellSize + childZ * sourceCellSize + dz;
                            int columnTop = 0;
                            bool sawSolid = false;
                            bool leftGroundedRun = false;
                            for (int y = 0; y < CH; ++y) {
                                const bool sourceSolid = blockAtLocal(blocks, x, y, z) != 0;
                                const bool parentSolid = blockAtLocal(parentBlocks, x, y, z) != 0;
                                if (sourceSolid != parentSolid) sameLodOccupancy = false;

                                if (parentSolid) {
                                    if (!sawSolid && y != 0) allColumnsGrounded = false;
                                    if (leftGroundedRun) allColumnsGrounded = false;
                                    sawSolid = true;
                                    columnTop = y + 1;
                                } else if (sawSolid) {
                                    leftGroundedRun = true;
                                }
                            }
                            if (!sawSolid) {
                                allColumnsGrounded = false;
                                continue;
                            }
                            childTop = std::max(childTop, columnTop);
                        }
                    }
                    cell.childTopY2[static_cast<size_t>(cell.childTopCount++)] = childTop * 2;
                    topY = std::max(topY, childTop);
                }
            }

            cell.groundedSingleSpan = allColumnsGrounded && sameLodOccupancy &&
                                      cell.childTopCount == childCellCount && topY > 0;
            cell.targetY2 = topY * 2;
        }
    }

    // Leave one parent-cell ring around floating/mixed cells on the fine mesh.
    // These cells do not have matching child coverage, so morphing right up to
    // their edge would open a crack while the neighboring surface stays put.
    for (int cz = 0; cz < cellsPerAxis; ++cz) {
        for (int cx = 0; cx < cellsPerAxis; ++cx) {
            ParentCell& cell = cells[cellIndex(cx, cz)];
            bool safe = cell.groundedSingleSpan;
            for (int dz = -1; dz <= 1 && safe; ++dz) {
                for (int dx = -1; dx <= 1; ++dx) {
                    const int nx = cx + dx, nz = cz + dz;
                    if (nx < 0 || nx >= cellsPerAxis || nz < 0 || nz >= cellsPerAxis) continue;
                    if (!cells[cellIndex(nx, nz)].groundedSingleSpan) {
                        safe = false;
                        break;
                    }
                }
            }
            cell.safeToMorph = safe;
        }
    }

    mesh.morphY2.assign(mesh.vertices.size(), kNoMorph);
    if (mesh.indices.size() % 6 != 0) return;

    for (size_t i = 0; i + 5 < mesh.indices.size(); i += 6) {
        // Both mesher paths emit each quad as (0,1,2, 0,2,3).
        const uint32_t vertexIndices[4] = {
            mesh.indices[i], mesh.indices[i + 1], mesh.indices[i + 2], mesh.indices[i + 5]
        };
        if (mesh.indices[i + 3] != vertexIndices[0] ||
            mesh.indices[i + 4] != vertexIndices[2])
            continue;

        uint32_t packed[4];
        int face = -1;
        int minX = CS * 2, maxX = 0;
        int minZ = CS * 2, maxZ = 0;
        bool sameFace = true;
        for (int q = 0; q < 4; ++q) {
            const uint32_t vi = vertexIndices[q];
            if (vi >= mesh.vertices.size()) { sameFace = false; break; }
            packed[q] = mesh.vertices[vi];
            const int f = static_cast<int>((packed[q] >> 8) & 0x7u);
            if (q == 0) face = f;
            else if (f != face) sameFace = false;
            minX = std::min(minX, static_cast<int>((packed[q] >> 26) & 0x3Fu));
            maxX = std::max(maxX, static_cast<int>((packed[q] >> 26) & 0x3Fu));
            minZ = std::min(minZ, static_cast<int>((packed[q] >> 11) & 0x3Fu));
            maxZ = std::max(maxZ, static_cast<int>((packed[q] >> 11) & 0x3Fu));
        }
        if (!sameFace) continue;

        if (face == FACE_PY) {
            const int cx = halfCoordCell((minX + maxX) / 2);
            const int cz = halfCoordCell((minZ + maxZ) / 2);
            if (cx < 0 || cz < 0) continue;
            const ParentCell& cell = cells[cellIndex(cx, cz)];
            if (!cell.safeToMorph) continue;
            for (uint32_t vi : vertexIndices) mesh.morphY2[vi] =
                encodeMorphYFromHalfUnits(cell.targetY2);
            continue;
        }

        if (face != FACE_PX && face != FACE_NX &&
            face != FACE_PZ && face != FACE_NZ)
            continue;

        // Choose the parent cells on both sides of this wall segment. Internal
        // source walls collapse to the lower parent top; matching parent walls
        // are emitted below as degenerate quads that grow during the morph.
        int insideX2 = (minX + maxX) / 2;
        int insideZ2 = (minZ + maxZ) / 2;
        int outsideX2 = insideX2;
        int outsideZ2 = insideZ2;
        if (face == FACE_PX) {
            insideX2 = minX - 1;
            outsideX2 = minX + 1;
        } else if (face == FACE_NX) {
            insideX2 = maxX + 1;
            outsideX2 = maxX - 1;
        } else if (face == FACE_PZ) {
            insideZ2 = minZ - 1;
            outsideZ2 = minZ + 1;
        } else {
            insideZ2 = maxZ + 1;
            outsideZ2 = maxZ - 1;
        }
        const int inCX = halfCoordCell(insideX2);
        const int inCZ = halfCoordCell(insideZ2);
        const int outCX = halfCoordCell(outsideX2);
        const int outCZ = halfCoordCell(outsideZ2);
        if (inCX < 0 || inCZ < 0) continue;
        const ParentCell& inside = cells[cellIndex(inCX, inCZ)];
        if (!inside.safeToMorph) continue;

        const bool chunkEdge =
            (face == FACE_PX && minX == CS * 2) ||
            (face == FACE_NX && maxX == 0) ||
            (face == FACE_PZ && minZ == CS * 2) ||
            (face == FACE_NZ && maxZ == 0);
        if (chunkEdge) {
            // The coarser mesh has an outer skirt along the chunk edge. Raise
            // only the child top endpoints to the parent top; keep the skirt
            // floor fixed so it still closes against its neighbor.
            for (uint32_t vi : vertexIndices) {
                const int y2 = static_cast<int>((mesh.vertices[vi] >> 17) & 0x1FFu);
                const bool isChildTop = std::find(inside.childTopY2.begin(),
                    inside.childTopY2.begin() + inside.childTopCount, y2) !=
                    inside.childTopY2.begin() + inside.childTopCount;
                if (isChildTop)
                    mesh.morphY2[vi] = encodeMorphYFromHalfUnits(inside.targetY2);
            }
            continue;
        }

        if (outCX < 0 || outCZ < 0) continue;
        const ParentCell& outside = cells[cellIndex(outCX, outCZ)];
        if (!outside.safeToMorph) continue;
        const bool crossesParentBoundary = inCX != outCX || inCZ != outCZ;
        const int collapseY2 = std::min(inside.targetY2, outside.targetY2);

        for (uint32_t vi : vertexIndices) {
            const int targetY2 = crossesParentBoundary
                ? collapseY2 : inside.targetY2;
            mesh.morphY2[vi] = encodeMorphYFromHalfUnits(targetY2);
        }
    }

    // A child edge can be missing a wall or have the opposite facing from the
    // coarse union's wall (e.g. a saddle within one parent cell). Collapse all
    // child walls at parent-cell boundaries and grow the exact parent wall from
    // zero area. This keeps the endpoint identical without screen-door fades.
    auto parentCellBlockAt = [&](int cx, int y, int cz) {
        for (int dz = 0; dz < parentCellSize; ++dz)
            for (int dx = 0; dx < parentCellSize; ++dx) {
                const int id = blockAtLocal(parentBlocks,
                    cx * parentCellSize + dx, y, cz * parentCellSize + dz);
                if (id != 0) return id;
            }
        return 0;
    };
    auto emitMorphWall = [&](int x0, int yLow2, int z0,
                             int x1, int yHigh2, int z1,
                             int face, int texId) {
        const size_t firstVertex = mesh.vertices.size();
        const int yLow = yLow2 / 2;
        // Start as a zero-area line at the lower parent height. The vertex
        // targets open it into the parent side wall as morph approaches 1.
        if (face == FACE_PX) {
            emitQuad(mesh, x1,yLow,z0, x1,yLow,z1, x1,yLow,z1, x1,yLow,z0, face, texId);
        } else if (face == FACE_NX) {
            emitQuad(mesh, x0,yLow,z1, x0,yLow,z0, x0,yLow,z0, x0,yLow,z1, face, texId);
        } else if (face == FACE_PZ) {
            emitQuad(mesh, x1,yLow,z1, x0,yLow,z1, x0,yLow,z1, x1,yLow,z1, face, texId);
        } else {
            emitQuad(mesh, x0,yLow,z0, x1,yLow,z0, x1,yLow,z0, x0,yLow,z0, face, texId);
        }
        mesh.morphY2.resize(mesh.vertices.size(), kNoMorph);
        mesh.morphY2[firstVertex + 0] = encodeMorphYFromHalfUnits(yLow2);
        mesh.morphY2[firstVertex + 1] = encodeMorphYFromHalfUnits(yLow2);
        mesh.morphY2[firstVertex + 2] = encodeMorphYFromHalfUnits(yHigh2);
        mesh.morphY2[firstVertex + 3] = encodeMorphYFromHalfUnits(yHigh2);
    };
    auto emitParentWall = [&](int highCX, int highCZ, int lowY,
                              int face, int x0, int z0, int x1, int z1) {
        const int highY = cells[cellIndex(highCX, highCZ)].targetY2 / 2;
        if (highY <= lowY) return;

        const int topId = parentCellBlockAt(highCX, highY - 1, highCZ);
        if (highY - lowY <= parentCellSize) {
            emitMorphWall(x0, lowY * 2, z0, x1, highY * 2, z1,
                          face, safeTexId(lib, topId, FACE_PY));
            return;
        }

        int runStart = lowY;
        int runTex = safeTexId(lib, parentCellBlockAt(highCX, lowY, highCZ), face);
        for (int y = lowY + 1; y < highY; ++y) {
            const int tex = safeTexId(lib, parentCellBlockAt(highCX, y, highCZ), face);
            if (tex == runTex) continue;
            emitMorphWall(x0, runStart * 2, z0, x1, y * 2, z1, face, runTex);
            runStart = y;
            runTex = tex;
        }
        emitMorphWall(x0, runStart * 2, z0, x1, highY * 2, z1, face, runTex);
    };

    for (int cz = 0; cz < cellsPerAxis; ++cz) {
        for (int cx = 0; cx + 1 < cellsPerAxis; ++cx) {
            const ParentCell& left = cells[cellIndex(cx, cz)];
            const ParentCell& right = cells[cellIndex(cx + 1, cz)];
            if (!left.safeToMorph || !right.safeToMorph ||
                left.targetY2 == right.targetY2) continue;
            const bool leftIsHigh = left.targetY2 > right.targetY2;
            const int highCx = leftIsHigh ? cx : cx + 1;
            const int lowY = std::min(left.targetY2, right.targetY2) / 2;
            const int x = (cx + 1) * parentCellSize;
            const int z0 = cz * parentCellSize;
            const int z1 = z0 + parentCellSize;
            const int face = leftIsHigh ? FACE_PX : FACE_NX;
            emitParentWall(highCx, cz, lowY, face, x, z0, x, z1);
        }
    }
    for (int cz = 0; cz + 1 < cellsPerAxis; ++cz) {
        for (int cx = 0; cx < cellsPerAxis; ++cx) {
            const ParentCell& north = cells[cellIndex(cx, cz)];
            const ParentCell& south = cells[cellIndex(cx, cz + 1)];
            if (!north.safeToMorph || !south.safeToMorph ||
                north.targetY2 == south.targetY2) continue;
            const bool northIsHigh = north.targetY2 > south.targetY2;
            const int highCz = northIsHigh ? cz : cz + 1;
            const int lowY = std::min(north.targetY2, south.targetY2) / 2;
            const int z = (cz + 1) * parentCellSize;
            const int x0 = cx * parentCellSize;
            const int x1 = x0 + parentCellSize;
            const int face = northIsHigh ? FACE_PZ : FACE_NZ;
            emitParentWall(cx, highCz, lowY, face, x0, z, x1, z);
        }
    }
}

ChunkMeshData ChunkMesher::buildMerged(const std::vector<BlockId>& blocks,
                                        const BlockLib& lib,
                                        int mergeN) {
    // Grob nur in X/Z (N×N-Spalten), EXAKT in Y. Die alte N³-Zellen-Variante
    // ("solide, wenn irgendein Block im Würfel solide") rundete jede Oberfläche
    // auf das nächste N-Vielfache AUF: flaches Gelände sprang an jeder LOD-Band-
    // grenze um bis zu N-1 Blöcke — sichtbar als Terrassen-Ringe, die der Kamera
    // folgen, und der LOD-Cross-Fade flimmerte zwischen verschieden hohen Flächen.
    // Mit exakter Y-Höhe ist flaches Gelände in JEDEM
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
                                    const TerrainColumnFn& col, const BlockLib& lib,
                                    const ColumnEditIndex* edits,
                                    const NeighborMasks* transitionNeighbors,
                                    uint8_t transitionMask) {
    // Terrain mesh from a height source. The adaptive path keeps the exact sampled
    // surface heights and globally aligned neighbor samples; the legacy fallback
    // below still emits flat max-height cells and skirts.
    ChunkMeshData out;
    out.lodLevel = lod;

    const int N = std::min(1 << (lod - 3), CS); // Zellgröße: lod4→2, 5→4, 6→8, 7→16
    if (kUseAdaptiveFarTriangles) {
        const TerrainColumnSpansFn baseSpans = [&col](int wx, int wz) {
            return spansFromColumn(col(wx, wz));
        };
        const TerrainColumnSpansFn spans = [&col, edits](int wx, int wz) {
            ColumnSpans base = spansFromColumn(col(wx, wz));
            if (!edits) return base;
            const auto it = edits->find(columnKey(wx, wz));
            return it == edits->end() ? base : applyColumnEdits(base, it->second);
        };
        return buildFarSpans(chunkX * CS, chunkZ * CS, N, CS / N, lod,
                             /*cellUnits=*/false, /*quantize=*/(N == CS), spans, lib, edits,
                             (lod >= 4 && lod <= 6) ? &spans : nullptr,
                             edits ? &baseSpans : nullptr,
                             transitionNeighbors, transitionMask);
    }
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
        int mn = CH * 4, mx = 0;
        for (size_t i = 0; i < out.vertices.size(); ++i) {
            const uint32_t v = out.vertices[i];
            int y = static_cast<int>((v >> 17) & 0x1FF) * 2;
            if (y < mn) mn = y;
            if (y > mx) mx = y;
            if (i < out.morphY2.size() && out.morphY2[i] != kNoMorph) {
                const int targetY = static_cast<int>(out.morphY2[i]);
                if (targetY < mn) mn = targetY;
                if (targetY > mx) mx = targetY;
            }
        }
        out.minY = mn / 4;
        out.maxY = (mx + 3) / 4;
    }
    return out;
}

ChunkMeshData ChunkMesher::buildFarRegion(int regionX, int regionZ,
                                          const TerrainColumnFn& col, const BlockLib& lib,
                                          const ColumnEditIndex* edits) {
    if (kUseAdaptiveFarTriangles) {
        constexpr int RC = 8;
        const TerrainColumnSpansFn baseSpans = [&col](int wx, int wz) {
            return spansFromColumn(col(wx, wz));
        };
        const TerrainColumnSpansFn spans = [&col, edits](int wx, int wz) {
            ColumnSpans base = spansFromColumn(col(wx, wz));
            if (!edits) return base;
            const auto it = edits->find(columnKey(wx, wz));
            return it == edits->end() ? base : applyColumnEdits(base, it->second);
        };
        return buildFarSpans(regionX * RC * CS, regionZ * RC * CS, CS, RC, 7,
                             /*cellUnits=*/true, /*quantize=*/true, spans, lib, edits,
                             nullptr, edits ? &baseSpans : nullptr);
    }

    // Fern-Region (Phase 3): wie buildFar bei lod 7 (Zelle = 16 Blöcke), aber EIN Mesh
    // für die ganze 8×8-Chunk-Region. x/z stehen in 4-Block-Einheiten im Vertex
    // (0..32) — der Fern-Region-Shader skaliert mit uCoordScaleXZ=8; y bleibt in
    // Blöcken. Sampling (4er-Subsample) und Höhen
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
            // emitQuad verdoppelt seine Eingaben in packed half-units; zwei
            // Eingabeeinheiten ergeben so die 16-Block-Zellkante bei shader scale 8.
            const int x0 = gx * 2, x1 = (gx + 1) * 2;
            const int z0 = gz * 2, z1 = (gz + 1) * 2;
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
// Terrain ohne Overhangs liefert genau EINEN Span [0, top) je Spalte. Im bisherigen
// LOD bleiben Zellvereinigung und Skirts erhalten; LOD 7 ersetzt nur die geerdete
// Deckfläche durch das adaptive Höhenfeld und behält die Fern-Spans für Inseln.
//
// Chunk-Tile und Region-Tile laufen jetzt durch DIESELBE Funktion (vorher zwei
// handgepflegte Kopien): die Bit-Identität der Übernahme-Überlappung ist damit
// strukturell garantiert statt manuell nachgezogen.
ChunkMeshData ChunkMesher::buildFarSpans(int baseX, int baseZ, int N, int C, int lod,
                                         bool cellUnits, bool quantize,
                                         const TerrainColumnSpansFn& col, const BlockLib& lib,
                                         const ColumnEditIndex* edits,
                                         const TerrainColumnSpansFn* morphParent,
                                         const TerrainColumnSpansFn* editBase,
                                         const NeighborMasks* transitionNeighbors,
                                         uint8_t transitionMask) {
    ChunkMeshData out;
    out.lodLevel = lod;

    // A world column participates in cell collection, filter kernels, morph
    // targets and skirts. Reuse each sampled column within this mesh build.
    std::unordered_map<int64_t, ColumnSpans> columnCache;
    const TerrainColumnSpansFn cachedColumn = [&col, &columnCache](int wx, int wz) {
        const int64_t k = columnKey(wx, wz);
        auto it = columnCache.find(k);
        if (it == columnCache.end())
            it = columnCache.emplace(k, col(wx, wz)).first;
        return it->second;
    };
    std::unordered_map<int64_t, ColumnSpans> parentColumnCache;
    TerrainColumnSpansFn cachedParentColumn;
    if (morphParent) {
        cachedParentColumn = [&morphParent, &parentColumnCache](int wx, int wz) {
            const int64_t k = columnKey(wx, wz);
            auto it = parentColumnCache.find(k);
            if (it == parentColumnCache.end())
                it = parentColumnCache.emplace(k, (*morphParent)(wx, wz)).first;
            return it->second;
        };
    }
    std::unordered_map<int64_t, ColumnSpans> editBaseCache;
    TerrainColumnSpansFn cachedEditBase;
    if (editBase) {
        cachedEditBase = [&editBase, &editBaseCache](int wx, int wz) {
            const int64_t k = columnKey(wx, wz);
            auto it = editBaseCache.find(k);
            if (it == editBaseCache.end())
                it = editBaseCache.emplace(k, (*editBase)(wx, wz)).first;
            return it->second;
        };
    }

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
                const ColumnSpans cs = cachedColumn(wx0 + dx, wz0 + dz);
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

            // Vereinigung der Spans je Konnektivitätsklasse. Ein grobes Zellen-
            // footprint darf überlappende Spans aus verschiedenen X/Z-Proben
            // vereinigen, aber ein schwebender Span darf dadurch nicht in den
            // Bodenspan einfließen: dessen Seitenwand würde sonst vom Boden bis
            // zur Insel reichen und als langer Rasterstreifen sichtbar werden.
            std::sort(raw.begin(), raw.end(),
                      [](const ColumnSpan& a, const ColumnSpan& b) { return a.y0 < b.y0; });
            std::vector<ColumnSpan> merged;
            for (int floatingClass = 0; floatingClass <= 1; ++floatingClass) {
                std::vector<ColumnSpan> classSpans;
                for (const ColumnSpan& sp : raw) {
                    if ((sp.y0 > 0 ? 1 : 0) == floatingClass)
                        classSpans.push_back(sp);
                }
                for (const ColumnSpan& sp : classSpans) {
                    if (!merged.empty() &&
                        (merged.back().y0 > 0 ? 1 : 0) == floatingClass &&
                        sp.y0 <= merged.back().y1) {
                        if (sp.y1 > merged.back().y1) { // höherer Beitrag stellt das Material
                            merged.back().y1   = sp.y1;
                            merged.back().top  = sp.top;
                            merged.back().side = sp.side;
                        }
                    } else {
                        merged.push_back(sp);
                    }
                }
            }
            std::sort(merged.begin(), merged.end(),
                      [](const ColumnSpan& a, const ColumnSpan& b) { return a.y0 < b.y0; });

            // Die feste Span-Grenze darf keine Luftspalten zuschütten: das würde
            // entfernte Inseln zu einer durchgehenden Säule verbinden. Behalte
            // daher den Bodenspan sowie die höchsten schwebenden Spans.
            if (static_cast<int>(merged.size()) > kMaxColumnSpans) {
                size_t groundIndex = merged.size();
                for (size_t i = 0; i < merged.size(); ++i) {
                    if (merged[i].y0 <= 0) {
                        groundIndex = i;
                        break;
                    }
                }

                std::vector<ColumnSpan> kept;
                kept.reserve(kMaxColumnSpans);
                if (groundIndex < merged.size()) kept.push_back(merged[groundIndex]);
                for (size_t i = merged.size(); i > 0 && kept.size() < kMaxColumnSpans; --i) {
                    const size_t candidate = i - 1;
                    if (candidate != groundIndex) kept.push_back(merged[candidate]);
                }
                std::sort(kept.begin(), kept.end(),
                          [](const ColumnSpan& a, const ColumnSpan& b) { return a.y0 < b.y0; });
                merged = std::move(kept);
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

    // Far chunk LODs and LOD-7 regions use sampled heightfields. Steep or curved
    // cells get a center fan; flat cells retain just two triangles. The old cell
    // union is still used for spans/materials, but never supplies a replacement
    // vertex height: using each cell's maximum here made sloped terrain form
    // raised, grid-shaped plates. Shared world-space samples keep chunk tiles and
    // region meshes watertight.
    const bool triangulateGround = kUseAdaptiveFarTriangles && lod >= 4;
    const bool canMorphToParent = !cellUnits && morphParent && lod >= 4 && lod <= 6;
    const int parentStep = std::max(1, std::min(CS, N * 2));
    const int parentCellSize2 = parentStep * 2;
    const int parentFallbackStep2 = std::max(1, parentStep / 2);
    const int parentLod = lod + 1;
    const bool parentQuantize = parentStep == CS;
    // Adjacent adaptive chunks share globally aligned edge samples. Their
    // conservative vertical skirts are redundant and show up as parallel dark
    // stripes on gently sloped terrain. Keep skirts for edited chunks, whose
    // sharp geometry deliberately does not morph. LOD 6 still needs skirts only
    // at the outer edge of its LOD-7 region, where the region tile has its wall.
    auto floorMod = [](int value, int divisor) {
        const int remainder = value % divisor;
        return remainder < 0 ? remainder + divisor : remainder;
    };
    auto keepPerimeterSkirt = [&](int face) {
        if (!canMorphToParent || (edits && !edits->empty())) return true;
        if (lod <= 5) return false;
        if (lod != 6 || parentLod != 7 || !parentQuantize) return true;
        constexpr int regionSize = CS * 8;
        switch (face) {
            case FACE_NX: return floorMod(baseX, regionSize) == 0;
            case FACE_PX: return floorMod(baseX + CS, regionSize) == 0;
            case FACE_NZ: return floorMod(baseZ, regionSize) == 0;
            case FACE_PZ: return floorMod(baseZ + CS, regionSize) == 0;
            default: return true;
        }
    };
    if (triangulateGround) {
        struct GroundPoint {
            int y = 0;
            BlockId top = 0;
            bool valid = false;
        };
        struct GroundSampleCache {
            std::unordered_map<int64_t, GroundPoint> raw;
            std::unordered_map<int64_t, GroundPoint> filtered;
        };
        GroundSampleCache currentGroundCache;
        GroundSampleCache parentGroundCache;
        constexpr int kSurfaceSpacing = 16;
        const int subdivisions = std::max(1, N / kSurfaceSpacing);
        const int surfaceStep = std::max(1, N / subdivisions);
        const int surfaceCells = C * subdivisions;
        const int nodeStride = surfaceCells + 1;
        auto nodeIdx = [nodeStride](int gx, int gz) {
            return static_cast<size_t>(gz) * nodeStride + gx;
        };
        auto quantizedTop = [&](int y, bool shouldQuantize) {
            y = std::clamp(y, 0, CH);
            if (!shouldQuantize || y <= 0) return y;
            return std::min(((y + FAR_Y_QUANT / 2) / FAR_Y_QUANT) * FAR_Y_QUANT, CH);
        };
        // Edits are special geometry: do not blur their height into nearby
        // terrain samples. cellEdited includes placements and removals and is
        // already indexed on the globally aligned LOD cell grid.
        auto editedInFilterFootprint = [&](int wx, int wz, int radius) {
            const int gx0 = floorDiv(wx - radius - baseX, N);
            const int gx1 = floorDiv(wx + radius - baseX, N);
            const int gz0 = floorDiv(wz - radius - baseZ, N);
            const int gz1 = floorDiv(wz + radius - baseZ, N);
            for (int gz = gz0; gz <= gz1; ++gz) {
                if (gz < -1 || gz > C) continue;
                for (int gx = gx0; gx <= gx1; ++gx) {
                    if (gx < -1 || gx > C) continue;
                    if (!cellEdited[idx(gx, gz)].empty()) return true;
                }
            }
            return false;
        };
        auto rawGroundAt = [&](const TerrainColumnSpansFn& sampler,
                               int wx, int wz, int sampleLod,
                               GroundSampleCache& cache) {
            const int64_t key = columnKey(wx, wz);
            if (const auto found = cache.raw.find(key); found != cache.raw.end())
                return found->second;
            GroundPoint point;
            const ColumnSpans spans = sampler(wx, wz);
            for (int i = 0; i < spans.count; ++i) {
                if (spans.s[i].y0 > 0) continue;
                BlockId top = spans.s[i].top;
                BlockId side = spans.s[i].side;
                if (top != 0 && lib.blockCulledAt(top, sampleLod)) top = 0;
                if (side != 0 && lib.blockCulledAt(side, sampleLod)) side = 0;
                if (top == 0) top = side;
                if (top == 0) continue;
                point.y = std::clamp(spans.s[i].y1, 0, CH);
                point.top = top;
                point.valid = true;
                break;
            }
            cache.raw.emplace(key, point);
            return point;
        };
        auto filteredGroundAt = [&](const TerrainColumnSpansFn& sampler,
                                    int wx, int wz, int sampleLod,
                                    int sampleInterval, bool quantizeHeight,
                                    GroundSampleCache& cache) {
            const int64_t key = columnKey(wx, wz);
            if (const auto found = cache.filtered.find(key);
                found != cache.filtered.end())
                return found->second;
            GroundPoint center = rawGroundAt(sampler, wx, wz, sampleLod, cache);
            if (!center.valid) {
                cache.filtered.emplace(key, center);
                return center;
            }

            // A separable 3x3 binomial low-pass attenuates wavelengths which
            // would alias at this LOD's sample spacing. The kernel is centered
            // on the world-space vertex, so adjacent chunks and parent targets
            // evaluate the same surface at shared coordinates.
            const int radius = std::max(1, sampleInterval / 2);
            if (editedInFilterFootprint(wx, wz, radius)) {
                center.y = quantizedTop(center.y, quantizeHeight);
                cache.filtered.emplace(key, center);
                return center;
            }

            constexpr int weights[3] = {1, 2, 1};
            int weightedHeight = 0;
            int totalWeight = 0;
            for (int dz = -1; dz <= 1; ++dz) {
                for (int dx = -1; dx <= 1; ++dx) {
                    const GroundPoint sample = (dx == 0 && dz == 0)
                        ? center
                        : rawGroundAt(sampler, wx + dx * radius, wz + dz * radius,
                                      sampleLod, cache);
                    if (!sample.valid) continue;
                    const int weight = weights[dx + 1] * weights[dz + 1];
                    weightedHeight += sample.y * weight;
                    totalWeight += weight;
                }
            }

            if (totalWeight > 0)
                center.y = (weightedHeight + totalWeight / 2) / totalWeight;
            center.y = quantizedTop(center.y, quantizeHeight);
            cache.filtered.emplace(key, center);
            return center;
        };
        auto sampleGround = [&](int wx, int wz) {
            return filteredGroundAt(cachedColumn, wx, wz, lod, surfaceStep, quantize,
                                    currentGroundCache);
        };

        // The child morphs toward the exact adaptive surface of its next coarser
        // LOD. Match its sample spacing, height quantization, refinement test,
        // and triangle split so the endpoints coincide when the meshes exchange.
        struct ParentPoint {
            int x2 = 0, z2 = 0, y = 0;
            BlockId top = 0;
            bool valid = false;
        };
        auto sampleParentGround = [&](int wx2, int wz2) {
            ParentPoint p{wx2, wz2, 0, 0, false};
            const GroundPoint sample = filteredGroundAt(
                cachedParentColumn, wx2 / 2, wz2 / 2, parentLod, parentStep,
                parentQuantize, parentGroundCache);
            p.y = sample.y;
            p.top = sample.top;
            p.valid = sample.valid;
            return p;
        };
        auto parentCellTop = [&](int wx2, int wz2) {
            const int x2 = floorDiv(wx2, parentCellSize2) * parentCellSize2;
            const int z2 = floorDiv(wz2, parentCellSize2) * parentCellSize2;
            const ParentPoint samples[5] = {
                sampleParentGround(x2 + parentStep, z2 + parentStep),
                sampleParentGround(x2,              z2),
                sampleParentGround(x2 + parentCellSize2, z2),
                sampleParentGround(x2 + parentCellSize2, z2 + parentCellSize2),
                sampleParentGround(x2,              z2 + parentCellSize2)
            };
            int bestY = -1;
            BlockId best = 0;
            for (const ParentPoint& sample : samples) {
                if (sample.valid && sample.top != 0 && sample.y > bestY) {
                    bestY = sample.y;
                    best = sample.top;
                }
            }
            if (best == 0) {
                // Match the parent cell's 4-block subsample fallback for a narrow
                // peak that missed all five explicit surface vertices.
                for (int dz2 = 0; dz2 < parentCellSize2; dz2 += parentFallbackStep2) {
                    for (int dx2 = 0; dx2 < parentCellSize2; dx2 += parentFallbackStep2) {
                        const ParentPoint sample = sampleParentGround(x2 + dx2, z2 + dz2);
                        if (sample.valid && sample.top != 0 && sample.y > bestY) {
                            bestY = sample.y;
                            best = sample.top;
                        }
                    }
                }
            }
            return best;
        };
        auto parentSurfaceY = [&](int wx2, int wz2, float& outY) -> bool {
            const int cellX2 = floorDiv(wx2, parentCellSize2) * parentCellSize2;
            const int cellZ2 = floorDiv(wz2, parentCellSize2) * parentCellSize2;
            const ParentPoint p00 = sampleParentGround(cellX2,      cellZ2);
            const ParentPoint p10 = sampleParentGround(cellX2 + parentCellSize2, cellZ2);
            const ParentPoint p11 = sampleParentGround(cellX2 + parentCellSize2,
                                                       cellZ2 + parentCellSize2);
            const ParentPoint p01 = sampleParentGround(cellX2, cellZ2 + parentCellSize2);
            const ParentPoint pc  = sampleParentGround(cellX2 + parentStep,
                                                       cellZ2 + parentStep);
            // A parent cell with missing ground samples is not a zero-height
            // plane. Keep the child vertex in place instead of morphing it down
            // to sea level and drawing a long triangle across the gap.
            if (!p00.valid || !p10.valid || !p11.valid || !p01.valid || !pc.valid)
                return false;
            const int lo = std::min({p00.y, p10.y, p11.y, p01.y});
            const int hi = std::max({p00.y, p10.y, p11.y, p01.y});
            const int mean = (p00.y + p10.y + p11.y + p01.y + 2) / 4;
            const bool refine = hi - lo >= 8 || std::abs(pc.y - mean) >= 4;

            auto interpolate = [&](const ParentPoint& a, const ParentPoint& b,
                                   const ParentPoint& c, float& outY) {
                const float abx = static_cast<float>(b.x2 - a.x2);
                const float abz = static_cast<float>(b.z2 - a.z2);
                const float acx = static_cast<float>(c.x2 - a.x2);
                const float acz = static_cast<float>(c.z2 - a.z2);
                const float apx = static_cast<float>(wx2 - a.x2);
                const float apz = static_cast<float>(wz2 - a.z2);
                const float denom = abx * acz - acx * abz;
                if (std::abs(denom) < 1.0e-5f) return false;
                const float wb = (apx * acz - acx * apz) / denom;
                const float wc = (abx * apz - apx * abz) / denom;
                const float wa = 1.0f - wb - wc;
                if (wa < -1.0e-4f || wb < -1.0e-4f || wc < -1.0e-4f) return false;
                outY = wa * a.y + wb * b.y + wc * c.y;
                return true;
            };

            float y = 0.0f;
            if (parentLod == 7 && parentQuantize) {
                // Region tiles subdivide their outside perimeter edges at the
                // endpoint average and fan those boundary cells around the
                // center. Match that exact local topology for LOD-6 targets.
                const int regionSize2 = CS * 8 * 2;
                auto floorMod = [&](int value) {
                    return value - floorDiv(value, regionSize2) * regionSize2;
                };
                const bool edgeX0 = floorMod(cellX2) == 0;
                const bool edgeX1 = floorMod(cellX2 + parentCellSize2) == 0;
                const bool edgeZ0 = floorMod(cellZ2) == 0;
                const bool edgeZ1 = floorMod(cellZ2 + parentCellSize2) == 0;
                if (edgeX0 || edgeX1 || edgeZ0 || edgeZ1) {
                    ParentPoint ring[8];
                    int ringCount = 0;
                    auto add = [&](const ParentPoint& p) { ring[ringCount++] = p; };
                    auto midpoint = [](const ParentPoint& a, const ParentPoint& b) {
                        return ParentPoint{(a.x2 + b.x2) / 2, (a.z2 + b.z2) / 2,
                                           (a.y + b.y) / 2, 0, a.valid && b.valid};
                    };
                    add(p00);
                    if (edgeZ0) add(midpoint(p00, p10));
                    add(p10);
                    if (edgeX1) add(midpoint(p10, p11));
                    add(p11);
                    if (edgeZ1) add(midpoint(p11, p01));
                    add(p01);
                    if (edgeX0) add(midpoint(p01, p00));

                    for (int i = 0; i < ringCount; ++i) {
                        const ParentPoint& a = ring[i];
                        const ParentPoint& b = ring[(i + 1) % ringCount];
                        if (interpolate(pc, a, b, y)) { outY = y; return true; }
                    }
                }
            }

            if (refine) {
                if (interpolate(p00, p10, pc, y) || interpolate(p10, p11, pc, y) ||
                    interpolate(p11, p01, pc, y) || interpolate(p01, p00, pc, y)) {
                    outY = y;
                    return true;
                }
            } else if (std::abs(p00.y - p11.y) <= std::abs(p10.y - p01.y)) {
                if (interpolate(p00, p10, p11, y) || interpolate(p00, p11, p01, y)) {
                    outY = y;
                    return true;
                }
            } else {
                if (interpolate(p00, p10, p01, y) || interpolate(p10, p11, p01, y)) {
                    outY = y;
                    return true;
                }
            }
            outY = static_cast<float>(mean);
            return true;
        };

        std::vector<GroundPoint> grid(static_cast<size_t>(nodeStride) * nodeStride);
        for (int gz = 0; gz <= surfaceCells; ++gz) {
            for (int gx = 0; gx <= surfaceCells; ++gx) {
                grid[nodeIdx(gx, gz)] = sampleGround(baseX + gx * surfaceStep,
                                                     baseZ + gz * surfaceStep);
            }
        }

        auto emitTriangle = [&](int x0, int y0, int z0,
                                int x1, int y1, int z1,
                                int x2, int y2, int z2,
                                int face, int texId) {
            const uint32_t base = static_cast<uint32_t>(out.vertices.size());
            // Region vertices use 4-block coordinate units (shader scale 8),
            // allowing adaptive points while staying in the packed vertex format.
            const int px0 = cellUnits ? x0 / 4 : x0 * 2;
            const int px1 = cellUnits ? x1 / 4 : x1 * 2;
            const int px2 = cellUnits ? x2 / 4 : x2 * 2;
            const int pz0 = cellUnits ? z0 / 4 : z0 * 2;
            const int pz1 = cellUnits ? z1 / 4 : z1 * 2;
            const int pz2 = cellUnits ? z2 / 4 : z2 * 2;
            out.vertices.push_back(packVertex(px0, y0 * 2, pz0, face, texId));
            out.vertices.push_back(packVertex(px1, y1 * 2, pz1, face, texId));
            out.vertices.push_back(packVertex(px2, y2 * 2, pz2, face, texId));
            out.indices.push_back(base + 0);
            out.indices.push_back(base + 1);
            out.indices.push_back(base + 2);
        };
        auto emitQuad = [&](int x0, int y0, int z0,
                            int x1, int y1, int z1,
                            int x2, int y2, int z2,
                            int x3, int y3, int z3,
                            int face, int texId) {
            emitTriangle(x0,y0,z0, x1,y1,z1, x2,y2,z2, face,texId);
            emitTriangle(x0,y0,z0, x2,y2,z2, x3,y3,z3, face,texId);
        };

        auto transitionBit = [](int face) -> uint8_t {
            switch (face) {
                case FACE_NX: return TERRAIN_TRANSITION_NX;
                case FACE_PX: return TERRAIN_TRANSITION_PX;
                case FACE_NZ: return TERRAIN_TRANSITION_NZ;
                case FACE_PZ: return TERRAIN_TRANSITION_PZ;
                default: return 0;
            }
        };
        auto neighborBoundaryPlane = [&](int face) -> const std::vector<uint8_t>* {
            if (!transitionNeighbors) return nullptr;
            switch (face) {
                case FACE_NX: return &transitionNeighbors->nX;
                case FACE_PX: return &transitionNeighbors->pX;
                case FACE_NZ: return &transitionNeighbors->nZ;
                case FACE_PZ: return &transitionNeighbors->pZ;
                default: return nullptr;
            }
        };
        auto neighborTopAt = [&](int face, int along) {
            const std::vector<uint8_t>* plane = neighborBoundaryPlane(face);
            if (!plane || plane->size() != static_cast<size_t>(CH) * CS) return -1;
            const int column = std::clamp(along, 0, CS - 1);
            for (int y = CH - 1; y >= 0; --y)
                if ((*plane)[static_cast<size_t>(y) * CS + column] != 0) return y + 1;
            return 0;
        };
        auto emitTransitionWall = [&](int face, int along0, int along1,
                                      int surfaceY0, int surfaceY1, int texId) {
            const uint8_t bit = transitionBit(face);
            const std::vector<uint8_t>* plane = neighborBoundaryPlane(face);
            if (!bit || !(transitionMask & bit) || !plane ||
                plane->size() != static_cast<size_t>(CH) * CS || along1 <= along0)
                return;

            const int span = along1 - along0;
            auto surfaceAt = [&](int offset) {
                const float t = static_cast<float>(offset) / static_cast<float>(span);
                return static_cast<int>(std::lround(
                    static_cast<float>(surfaceY0) +
                    static_cast<float>(surfaceY1 - surfaceY0) * t));
            };
            for (int offset = 0; offset < span; ++offset) {
                const int alongA = along0 + offset;
                const int alongB = alongA + 1;
                const int neighborA = neighborTopAt(face, alongA);
                const int neighborB = neighborTopAt(face, alongB);
                if (neighborA < 0 || neighborB < 0) continue;

                const int surfaceA = surfaceAt(offset);
                const int surfaceB = surfaceAt(offset + 1);
                const int lowA = std::min(surfaceA, neighborA);
                const int highA = std::max(surfaceA, neighborA);
                const int lowB = std::min(surfaceB, neighborB);
                const int highB = std::max(surfaceB, neighborB);
                if (lowA == highA && lowB == highB) continue;

                switch (face) {
                    case FACE_NX:
                        emitQuad(0,lowB,alongB, 0,lowA,alongA,
                                 0,highA,alongA, 0,highB,alongB, face,texId);
                        break;
                    case FACE_PX:
                        emitQuad(CS,lowA,alongA, CS,lowB,alongB,
                                 CS,highB,alongB, CS,highA,alongA, face,texId);
                        break;
                    case FACE_NZ:
                        emitQuad(along0 + offset,lowA,0,
                                 along0 + offset + 1,lowB,0,
                                 along0 + offset + 1,highB,0,
                                 along0 + offset,highA,0, face,texId);
                        break;
                    case FACE_PZ:
                        emitQuad(along0 + offset + 1,lowB,CS,
                                 along0 + offset,lowA,CS,
                                 along0 + offset,highA,CS,
                                 along0 + offset + 1,highB,CS, face,texId);
                        break;
                    default: break;
                }
            }
        };

        constexpr int kSteepCellHeightRange = 8;
        constexpr int kSurfaceErrorThreshold = 4;
        for (int gz = 0; gz < surfaceCells; ++gz) {
            for (int gx = 0; gx < surfaceCells; ++gx) {
                const int coarseX = gx / subdivisions;
                const int coarseZ = gz / subdivisions;
                const ColumnSpans& spans = cell[idx(coarseX, coarseZ)];
                const ColumnSpan* ground = nullptr;
                for (int i = 0; i < spans.count; ++i) {
                    if (spans.s[i].y0 <= 0) { ground = &spans.s[i]; break; }
                }
                if (!ground) continue;

                const GroundPoint& p00 = grid[nodeIdx(gx,     gz)];
                const GroundPoint& p10 = grid[nodeIdx(gx + 1, gz)];
                const GroundPoint& p11 = grid[nodeIdx(gx + 1, gz + 1)];
                const GroundPoint& p01 = grid[nodeIdx(gx,     gz + 1)];
                const int x0 = gx * surfaceStep, x1 = (gx + 1) * surfaceStep;
                const int z0 = gz * surfaceStep, z1 = (gz + 1) * surfaceStep;
                GroundPoint center = sampleGround(baseX + x0 + surfaceStep / 2,
                                                  baseZ + z0 + surfaceStep / 2);
                if (!p00.valid && !p10.valid && !p11.valid && !p01.valid && !center.valid)
                    continue;

                int cornerMin = CH, cornerMax = 0, cornerSum = 0, validCorners = 0;
                auto includeCorner = [&](const GroundPoint& p) {
                    if (!p.valid) return;
                    cornerMin = std::min(cornerMin, p.y);
                    cornerMax = std::max(cornerMax, p.y);
                    cornerSum += p.y;
                    ++validCorners;
                };
                includeCorner(p00);
                includeCorner(p10);
                includeCorner(p11);
                includeCorner(p01);
                const int cornerMean = validCorners > 0
                    ? (cornerSum + validCorners / 2) / validCorners : 0;
                const bool refine = validCorners > 1 &&
                    (cornerMax - cornerMin >= kSteepCellHeightRange ||
                     (center.valid && std::abs(center.y - cornerMean) >= kSurfaceErrorThreshold));

                // Choose the material from the highest real sample in this small
                // cell. This limits material changes to 8 blocks and keeps texture
                // choice local instead of painting a whole 16-block cell from one
                // arbitrary span representative.
                int materialY = -1;
                BlockId topBlock = 0;
                auto considerMaterial = [&](const GroundPoint& p) {
                    if (p.valid && p.top != 0 && p.y > materialY) {
                        materialY = p.y;
                        topBlock = p.top;
                    }
                };
                considerMaterial(center);
                considerMaterial(p00);
                considerMaterial(p10);
                considerMaterial(p11);
                considerMaterial(p01);
                if (topBlock == 0) topBlock = ground->top;
                // Match the material sample used by the coarser parent surface
                // throughout the morph band.
                if (canMorphToParent) {
                    const BlockId parentTop = parentCellTop(baseX * 2 + x0 * 2 + surfaceStep,
                                                            baseZ * 2 + z0 * 2 + surfaceStep);
                    if (parentTop != 0 && !lib.blockCulledAt(parentTop, parentLod))
                        topBlock = parentTop;
                }
                const int topTex = safeTexId(lib, topBlock, FACE_PY);

                const bool stitchBoundary = cellUnits &&
                    (gx == 0 || gx == surfaceCells - 1 || gz == 0 || gz == surfaceCells - 1);
                const bool completeSurfaceCell = center.valid && validCorners == 4;
                if (stitchBoundary && completeSurfaceCell) {
                    // The region perimeter carries the same 8-block edge vertices
                    // as its LOD-6 chunk neighbours. Midpoint heights stay on the
                    // LOD-7 edge line, so this is a real shared edge subdivision,
                    // not a skirt that merely hides a crack from one view angle.
                    struct EdgePoint { int x, y, z; };
                    std::array<EdgePoint, 8> ring{};
                    int ringCount = 0;
                    auto addPoint = [&](int x, int y, int z) {
                        ring[static_cast<size_t>(ringCount++)] = {x, y, z};
                    };
                    addPoint(x0, p00.y, z0);
                    if (gz == 0) addPoint(x0 + surfaceStep / 2,
                                          (p00.y + p10.y) / 2, z0);
                    addPoint(x1, p10.y, z0);
                    if (gx == surfaceCells - 1) addPoint(x1,
                                          (p10.y + p11.y) / 2, z0 + surfaceStep / 2);
                    addPoint(x1, p11.y, z1);
                    if (gz == surfaceCells - 1) addPoint(x0 + surfaceStep / 2,
                                          (p11.y + p01.y) / 2, z1);
                    addPoint(x0, p01.y, z1);
                    if (gx == 0) addPoint(x0, (p01.y + p00.y) / 2,
                                          z0 + surfaceStep / 2);

                    const int xm = x0 + surfaceStep / 2;
                    const int zm = z0 + surfaceStep / 2;
                    for (int i = 0; i < ringCount; ++i) {
                        const EdgePoint& a = ring[static_cast<size_t>(i)];
                        const EdgePoint& b = ring[static_cast<size_t>((i + 1) % ringCount)];
                        emitTriangle(xm,center.y,zm, a.x,a.y,a.z, b.x,b.y,b.z,
                                     FACE_ADAPTIVE_TOP,topTex);
                    }
                } else if (center.valid && validCorners < 4) {
                    // Clip a partial cell to its real grounded samples. Emitting
                    // the full fan here would turn absent corners into y=0 and
                    // create the long raster-like triangles seen near islands.
                    if (p00.valid && p10.valid)
                        emitTriangle(x0,p00.y,z0, x1,p10.y,z0,
                                     x0 + surfaceStep / 2,center.y,z0 + surfaceStep / 2,
                                     FACE_ADAPTIVE_TOP,topTex);
                    if (p10.valid && p11.valid)
                        emitTriangle(x1,p10.y,z0, x1,p11.y,z1,
                                     x0 + surfaceStep / 2,center.y,z0 + surfaceStep / 2,
                                     FACE_ADAPTIVE_TOP,topTex);
                    if (p11.valid && p01.valid)
                        emitTriangle(x1,p11.y,z1, x0,p01.y,z1,
                                     x0 + surfaceStep / 2,center.y,z0 + surfaceStep / 2,
                                     FACE_ADAPTIVE_TOP,topTex);
                    if (p01.valid && p00.valid)
                        emitTriangle(x0,p01.y,z1, x0,p00.y,z0,
                                     x0 + surfaceStep / 2,center.y,z0 + surfaceStep / 2,
                                     FACE_ADAPTIVE_TOP,topTex);
                } else if ((refine || canMorphToParent) && center.valid) {
                    // Morphable child LODs keep the center-fan topology even on
                    // gentle cells. The half-size fan edges line up with the
                    // parent's adaptive triangles, so child triangles stay within
                    // one parent plane at the morph endpoint.
                    const int xm = x0 + surfaceStep / 2;
                    const int zm = z0 + surfaceStep / 2;
                    emitTriangle(x0,p00.y,z0, x1,p10.y,z0, xm,center.y,zm, FACE_ADAPTIVE_TOP,topTex);
                    emitTriangle(x1,p10.y,z0, x1,p11.y,z1, xm,center.y,zm, FACE_ADAPTIVE_TOP,topTex);
                    emitTriangle(x1,p11.y,z1, x0,p01.y,z1, xm,center.y,zm, FACE_ADAPTIVE_TOP,topTex);
                    emitTriangle(x0,p01.y,z1, x0,p00.y,z0, xm,center.y,zm, FACE_ADAPTIVE_TOP,topTex);
                } else if (validCorners == 4 &&
                           std::abs(p00.y - p11.y) <= std::abs(p10.y - p01.y)) {
                    emitTriangle(x0,p00.y,z0, x1,p10.y,z0, x1,p11.y,z1, FACE_ADAPTIVE_TOP,topTex);
                    emitTriangle(x0,p00.y,z0, x1,p11.y,z1, x0,p01.y,z1, FACE_ADAPTIVE_TOP,topTex);
                } else if (validCorners == 4) {
                    emitTriangle(x0,p00.y,z0, x1,p10.y,z0, x0,p01.y,z1, FACE_ADAPTIVE_TOP,topTex);
                    emitTriangle(x1,p10.y,z0, x1,p11.y,z1, x0,p01.y,z1, FACE_ADAPTIVE_TOP,topTex);
                } else if (validCorners == 3) {
                    // Missing samples are holes in the grounded surface, not
                    // vertices at y=0. Preserve only the triangle formed by the
                    // three real corner samples.
                    if (!p00.valid) emitTriangle(x1,p10.y,z0, x1,p11.y,z1, x0,p01.y,z1, FACE_ADAPTIVE_TOP,topTex);
                    else if (!p10.valid) emitTriangle(x0,p00.y,z0, x1,p11.y,z1, x0,p01.y,z1, FACE_ADAPTIVE_TOP,topTex);
                    else if (!p11.valid) emitTriangle(x0,p00.y,z0, x1,p10.y,z0, x0,p01.y,z1, FACE_ADAPTIVE_TOP,topTex);
                    else emitTriangle(x0,p00.y,z0, x1,p10.y,z0, x1,p11.y,z1, FACE_ADAPTIVE_TOP,topTex);
                }

                // Close the outer boundary in the same adaptive base-grid segments as the
                // surface. A single 16-block wall here left clipped wedges where
                // the new fine-grid edge did not match the old coarse skirt.
                auto skirtFloorAt = [&](int ringX, int ringZ) {
                    return skirtFloor[idx(ringX, ringZ)];
                };
                const int sideTex = safeTexId(lib, ground->side, FACE_PX);
                if (gx == 0 && p00.valid && p01.valid) {
                    if (keepPerimeterSkirt(FACE_NX)) {
                        const int f = std::min({skirtFloorAt(-1,coarseZ), p00.y, p01.y});
                        if (f < std::max(p00.y,p01.y))
                            emitQuad(x0,f,z1, x0,f,z0, x0,p00.y,z0, x0,p01.y,z1,
                                     FACE_NX,sideTex);
                    }
                    emitTransitionWall(FACE_NX, z0, z1, p00.y, p01.y, sideTex);
                }
                if (gx == surfaceCells - 1 && p10.valid && p11.valid) {
                    if (keepPerimeterSkirt(FACE_PX)) {
                        const int f = std::min({skirtFloorAt(C,coarseZ), p10.y, p11.y});
                        if (f < std::max(p10.y,p11.y))
                            emitQuad(x1,f,z0, x1,f,z1, x1,p11.y,z1, x1,p10.y,z0,
                                     FACE_PX,sideTex);
                    }
                    emitTransitionWall(FACE_PX, z0, z1, p10.y, p11.y, sideTex);
                }
                if (gz == 0 && p00.valid && p10.valid) {
                    if (keepPerimeterSkirt(FACE_NZ)) {
                        const int f = std::min({skirtFloorAt(coarseX,-1), p00.y, p10.y});
                        if (f < std::max(p00.y,p10.y))
                            emitQuad(x0,f,z0, x1,f,z0, x1,p10.y,z0, x0,p00.y,z0,
                                     FACE_NZ,sideTex);
                    }
                    emitTransitionWall(FACE_NZ, x0, x1, p00.y, p10.y, sideTex);
                }
                if (gz == surfaceCells - 1 && p01.valid && p11.valid) {
                    if (keepPerimeterSkirt(FACE_PZ)) {
                        const int f = std::min({skirtFloorAt(coarseX,C), p01.y, p11.y});
                        if (f < std::max(p01.y,p11.y))
                            emitQuad(x1,f,z1, x0,f,z1, x0,p01.y,z1, x1,p11.y,z1,
                                     FACE_PZ,sideTex);
                    }
                    emitTransitionWall(FACE_PZ, x0, x1, p01.y, p11.y, sideTex);
                }
            }
        }

        std::vector<int> sideSegmentCenter2(out.vertices.size(), -1);
        std::vector<uint8_t> sideFloorVertex(out.vertices.size(), 0);
        for (size_t first = 0; first < out.vertices.size();) {
            const int face = static_cast<int>((out.vertices[first] >> 8) & 0x7u);
            if (face == FACE_ADAPTIVE_TOP) {
                ++first;
                continue;
            }
            size_t end = first + 1;
            while (end < out.vertices.size() &&
                   static_cast<int>((out.vertices[end] >> 8) & 0x7u) == face)
                ++end;
            if (face == FACE_PX || face == FACE_NX || face == FACE_PZ || face == FACE_NZ) {
                // Side quads are emitted as two independent triangles (six
                // consecutive vertices). Their midpoint identifies which coarse
                // skirt cell owns endpoints where neighboring floors differ.
                for (size_t quad = first; quad + 5 < end; quad += 6) {
                    int lo = std::numeric_limits<int>::max();
                    int hi = std::numeric_limits<int>::min();
                    for (size_t j = quad; j < quad + 6; ++j) {
                        const uint32_t v = out.vertices[j];
                        const int along = (face == FACE_PX || face == FACE_NX)
                            ? static_cast<int>((v >> 11) & 0x3Fu)
                            : static_cast<int>((v >> 26) & 0x3Fu);
                        lo = std::min(lo, along);
                        hi = std::max(hi, along);
                    }
                    const int center = (lo + hi) / 2;
                    for (size_t j = quad; j < quad + 6; ++j)
                        sideSegmentCenter2[j] = center;
                    sideFloorVertex[quad + 0] = 1;
                    sideFloorVertex[quad + 1] = 1;
                    sideFloorVertex[quad + 3] = 1;
                }
            }
            first = end;
        }

        auto parentSkirtFloorAt = [&](int face, int worldX2, int worldZ2) {
            int meshBaseX2 = baseX * 2;
            int meshBaseZ2 = baseZ * 2;
            int cellsPerAxis = CS / parentStep;
            if (parentLod == 7 && parentQuantize) {
                constexpr int regionSize2 = CS * 8 * 2;
                // The chunk's owning region determines which outward skirt is
                // the target at a shared region boundary, especially for negative
                // world coordinates where both neighboring regions meet at 0.
                meshBaseX2 = floorDiv(baseX * 2, regionSize2) * regionSize2;
                meshBaseZ2 = floorDiv(baseZ * 2, regionSize2) * regionSize2;
                cellsPerAxis = 8;
            }

            int gx = floorDiv(worldX2 - meshBaseX2, parentCellSize2);
            int gz = floorDiv(worldZ2 - meshBaseZ2, parentCellSize2);
            if (face == FACE_NX) gx = -1;
            else if (face == FACE_PX) gx = cellsPerAxis;
            else if (face == FACE_NZ) gz = -1;
            else if (face == FACE_PZ) gz = cellsPerAxis;
            else return 0;
            if (face == FACE_NX || face == FACE_PX)
                gz = std::clamp(gz, 0, cellsPerAxis - 1);
            else
                gx = std::clamp(gx, 0, cellsPerAxis - 1);

            const int cellX = meshBaseX2 / 2 + gx * parentStep;
            const int cellZ = meshBaseZ2 / 2 + gz * parentStep;
            const int sampleStep = std::max(1, parentStep / 4);
            const int half = parentStep / 2;
            int sub[4] = {0, 0, 0, 0};
            for (int dz = 0; dz < parentStep; dz += sampleStep) {
                for (int dx = 0; dx < parentStep; dx += sampleStep) {
                    const ColumnSpans spans = cachedParentColumn(cellX + dx, cellZ + dz);
                    int groundHeight = 0;
                    for (int s = 0; s < spans.count; ++s)
                        if (spans.s[s].y0 <= 0)
                            groundHeight = std::max(groundHeight, spans.s[s].y1);
                    int& quadrant = sub[(dz >= half ? 2 : 0) + (dx >= half ? 1 : 0)];
                    quadrant = std::max(quadrant, groundHeight);
                }
            }

            int floorHeight = std::min({sub[0], sub[1], sub[2], sub[3]});
            if (parentQuantize) floorHeight = (floorHeight / FAR_Y_QUANT) * FAR_Y_QUANT;
            floorHeight = std::min(floorHeight, CH);

            // The parent emits no wall when its conservative skirt floor lies
            // above the edge surface. Its actual wall floor is clamped by both
            // endpoint heights of the owning surface cell; match that exact
            // value so the child skirt can disappear completely on gentle hills.
            if (face == FACE_NX || face == FACE_PX) {
                const int edgeX2 = face == FACE_NX
                    ? meshBaseX2 : meshBaseX2 + cellsPerAxis * parentCellSize2;
                const int edgeZ0 = meshBaseZ2 + gz * parentCellSize2;
                const int edgeZ1 = edgeZ0 + parentCellSize2;
                const ParentPoint a = sampleParentGround(edgeX2, edgeZ0);
                const ParentPoint b = sampleParentGround(edgeX2, edgeZ1);
                if (a.valid && b.valid) floorHeight = std::min({floorHeight, a.y, b.y});
            } else {
                const int edgeZ2 = face == FACE_NZ
                    ? meshBaseZ2 : meshBaseZ2 + cellsPerAxis * parentCellSize2;
                const int edgeX0 = meshBaseX2 + gx * parentCellSize2;
                const int edgeX1 = edgeX0 + parentCellSize2;
                const ParentPoint a = sampleParentGround(edgeX0, edgeZ2);
                const ParentPoint b = sampleParentGround(edgeX1, edgeZ2);
                if (a.valid && b.valid) floorHeight = std::min({floorHeight, a.y, b.y});
            }
            return floorHeight;
        };

        if (canMorphToParent) {
            // One target per emitted vertex keeps the packed 32-bit vertex format
            // intact. The shader evaluates the camera-distance morph continuously;
            // shared edge coordinates receive the same parent-surface target.
            out.morphY2.resize(out.vertices.size(), kNoMorph);
            for (size_t i = 0; i < out.vertices.size(); ++i) {
                const uint32_t packed = out.vertices[i];
                const int face = static_cast<int>((packed >> 8) & 0x7u);
                const int x2 = static_cast<int>((packed >> 26) & 0x3Fu);
                const int y2 = static_cast<int>((packed >> 17) & 0x1FFu);
                const int z2 = static_cast<int>((packed >> 11) & 0x3Fu);
                const bool chunkEdge = x2 == 0 || x2 == CS * 2 ||
                                       z2 == 0 || z2 == CS * 2;
                if (face != FACE_ADAPTIVE_TOP && !chunkEdge) continue;
                const int worldX2 = baseX * 2 + x2;
                const int worldZ2 = baseZ * 2 + z2;
                if (editedInFilterFootprint(worldX2 / 2, worldZ2 / 2,
                                            std::max(1, parentStep / 2)))
                    continue; // player edits keep their own shape through LOD morphing
                bool targetParentSkirtFloor = false;
                if (face != FACE_ADAPTIVE_TOP) {
                    const GroundPoint fine = sampleGround(baseX + x2 / 2, baseZ + z2 / 2);
                    if (!fine.valid) continue;

                    bool keepSkirt = chunkEdge;
                    if (keepSkirt && parentLod == 7 && parentQuantize) {
                        // LOD-6 chunk skirts survive only on the outer perimeter
                        // of their 8x8 LOD-7 region. At internal chunk borders the
                        // region mesh has no wall, so collapse the whole skirt.
                        constexpr int regionSize2 = CS * 8 * 2;
                        auto floorMod = [](int value, int divisor) {
                            const int remainder = value % divisor;
                            return remainder < 0 ? remainder + divisor : remainder;
                        };
                        const int worldX2 = baseX * 2 + x2;
                        const int worldZ2 = baseZ * 2 + z2;
                        if ((face == FACE_PX || face == FACE_NX) &&
                            floorMod(worldX2, regionSize2) != 0)
                            keepSkirt = false;
                        if ((face == FACE_PZ || face == FACE_NZ) &&
                            floorMod(worldZ2, regionSize2) != 0)
                            keepSkirt = false;
                    }

                    if (keepSkirt) {
                        if (y2 > fine.y * 2) continue; // floating structures stay fixed
                        targetParentSkirtFloor = sideFloorVertex[i] != 0;
                    } else if (y2 > fine.y * 2) {
                        continue; // floating structures remain on their original mesh
                    }
                }
                float targetY = 0.0f;
                if (targetParentSkirtFloor) {
                    int floorX2 = worldX2;
                    int floorZ2 = worldZ2;
                    if (sideSegmentCenter2[i] >= 0) {
                        if (face == FACE_PX || face == FACE_NX)
                            floorZ2 = baseZ * 2 + sideSegmentCenter2[i];
                        else
                            floorX2 = baseX * 2 + sideSegmentCenter2[i];
                    }
                    targetY = static_cast<float>(parentSkirtFloorAt(face, floorX2, floorZ2));
                } else if (!parentSurfaceY(worldX2, worldZ2, targetY)) {
                    continue;
                }
                out.morphY2[i] = encodeMorphYFromBlocks(targetY);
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
            // Region-Tiles: zwei Eingabeeinheiten werden von emitQuad gepackt;
            // uCoordScaleXZ=8 bildet daraus eine 16-Block-Zellkante ab. Chunk-
            // Tiles verwenden weiterhin Blockkoordinaten.
            const int x0 = cellUnits ? gx * 2     : gx * N;
            const int x1 = cellUnits ? (gx + 1) * 2 : gx * N + N;
            const int z0 = cellUnits ? gz * 2     : gz * N;
            const int z1 = cellUnits ? (gz + 1) * 2 : gz * N + N;

            for (int i = 0; i < cs.count; ++i) {
                const ColumnSpan& sp = cs.s[i];
                // The grounded top is now the adaptive triangle heightfield.
                // Keep floating spans on the established tile/span geometry.
                if (triangulateGround && sp.y0 <= 0) continue;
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
    // The quad reducer consumes six indices per quad; adaptive terrain contains
    // three-index triangles and must retain their exact surface topology.
    if (!triangulateGround) mergeCoplanarQuads(out);
    if (canMorphToParent) {
        const size_t firstLateVertex = out.morphY2.size();
        // Keep the morph stream aligned with every emitted vertex. Floating-span
        // vertices keep the sentinel target so island rims never morph down to
        // the grounded terrain surface.
        out.morphY2.resize(out.vertices.size(), kNoMorph);
        if (!triangulateGround) {
            auto parentEdgeHeight = [&](int wx2, int wz2) {
                const ColumnSpans spans = cachedParentColumn(wx2 / 2, wz2 / 2);
                for (int i = 0; i < spans.count; ++i) {
                    if (spans.s[i].y0 > 0) continue;
                    const int h = std::clamp(spans.s[i].y1, 0, CH);
                    return h <= 0 ? 0 : std::min(((h + FAR_Y_QUANT / 2) / FAR_Y_QUANT) * FAR_Y_QUANT, CH);
                }
                return 0;
            };
            for (size_t i = firstLateVertex; i < out.vertices.size(); ++i) {
                const uint32_t packed = out.vertices[i];
                const int face = static_cast<int>((packed >> 8) & 0x7u);
                if (face != FACE_PX && face != FACE_NX && face != FACE_PZ && face != FACE_NZ)
                    continue;
                const int x2 = static_cast<int>((packed >> 26) & 0x3Fu);
                const int y2 = static_cast<int>((packed >> 17) & 0x1FFu);
                const int z2 = static_cast<int>((packed >> 11) & 0x3Fu);
                const bool edgeX = x2 == 0 || x2 == CS * 2;
                const bool edgeZ = z2 == 0 || z2 == CS * 2;
                if (!edgeX && !edgeZ) continue;

                const ColumnSpans fine = cachedColumn(baseX + x2 / 2, baseZ + z2 / 2);
                int fineY = 0;
                for (int s = 0; s < fine.count; ++s) {
                    if (fine.s[s].y0 <= 0) { fineY = fine.s[s].y1; break; }
                }
                if (y2 < fineY * 2) continue; // Skirt-Boden bleibt fest, nur Oberkante morpht.

                const float t = edgeX ? static_cast<float>(z2) / (CS * 2.0f)
                                      : static_cast<float>(x2) / (CS * 2.0f);
                const int h0 = edgeX ? parentEdgeHeight(baseX * 2 + x2, baseZ * 2)
                                     : parentEdgeHeight(baseX * 2, baseZ * 2 + z2);
                const int h1 = edgeX ? parentEdgeHeight(baseX * 2 + x2, baseZ * 2 + CS * 2)
                                     : parentEdgeHeight(baseX * 2 + CS * 2, baseZ * 2 + z2);
                out.morphY2[i] = encodeMorphYFromBlocks(h0 + (h1 - h0) * t);
            }
        }
    }

    // Player edits are objects, not samples of the terrain surface. In chunk
    // tiles the packed vertex format can retain their exact block silhouette;
    // the much larger LOD-7 region mesh keeps its existing coarse span proxy.
    if (edits && !cellUnits) {
        std::unordered_map<int64_t, ColumnSpans> editColumnCache;
        auto editedColumn = [&](int wx, int wz) -> const ColumnSpans& {
            const int64_t k = columnKey(wx, wz);
            auto it = editColumnCache.find(k);
            if (it == editColumnCache.end())
                it = editColumnCache.emplace(k, cachedColumn(wx, wz)).first;
            return it->second;
        };
        auto solidAt = [&](int wx, int y, int wz) {
            if (y < 0 || y >= CH) return false;
            const ColumnSpans& spans = editedColumn(wx, wz);
            for (int i = 0; i < spans.count; ++i)
                if (y >= spans.s[i].y0 && y < spans.s[i].y1) return true;
            return false;
        };
        auto baseSolidAt = [&](int wx, int y, int wz) {
            if (y < 0 || y >= CH || !editBase) return false;
            const ColumnSpans spans = cachedEditBase(wx, wz);
            for (int i = 0; i < spans.count; ++i)
                if (y >= spans.s[i].y0 && y < spans.s[i].y1) return true;
            return false;
        };

        const int tileEndX = baseX + C * N;
        const int tileEndZ = baseZ + C * N;
        for (const auto& [column, columnEdits] : *edits) {
            const int wx = static_cast<int>(column >> 32);
            const int wz = static_cast<int>(static_cast<int32_t>(column & 0xFFFFFFFF));
            if (wx < baseX || wx >= tileEndX || wz < baseZ || wz >= tileEndZ) continue;
            const int x = wx - baseX;
            const int z = wz - baseZ;
            for (const auto& [y, block] : columnEdits) {
                if (block == 0 || y < 0 || y >= CH ||
                    baseSolidAt(wx, y, wz) || !solidAt(wx, y, wz)) continue;
                const int px = x + 1;
                const int pz = z + 1;
                const int texTop = safeTexId(lib, block, FACE_PY);
                const int texBottom = safeTexId(lib, block, FACE_NY);
                if (!solidAt(wx, y + 1, wz))
                    emitQuad(out, x,y+1,z, px,y+1,z, px,y+1,pz, x,y+1,pz,
                             FACE_PY, texTop);
                if (!solidAt(wx, y - 1, wz))
                    emitQuad(out, x,y,pz, px,y,pz, px,y,z, x,y,z,
                             FACE_NY, texBottom);
                if (!solidAt(wx + 1, y, wz))
                    emitQuad(out, px,y,z, px,y,pz, px,y+1,pz, px,y+1,z,
                             FACE_PX, safeTexId(lib, block, FACE_PX));
                if (!solidAt(wx - 1, y, wz))
                    emitQuad(out, x,y,pz, x,y,z, x,y+1,z, x,y+1,pz,
                             FACE_NX, safeTexId(lib, block, FACE_NX));
                if (!solidAt(wx, y, wz + 1))
                    emitQuad(out, px,y,pz, x,y,pz, x,y+1,pz, px,y+1,pz,
                             FACE_PZ, safeTexId(lib, block, FACE_PZ));
                if (!solidAt(wx, y, wz - 1))
                    emitQuad(out, x,y,z, px,y,z, px,y+1,z, x,y+1,z,
                             FACE_NZ, safeTexId(lib, block, FACE_NZ));
            }
        }
        if (!out.morphY2.empty())
            out.morphY2.resize(out.vertices.size(), kNoMorph);
    }

    if (!out.vertices.empty()) {
        int mn = CH * 4, mx = 0;
        for (size_t i = 0; i < out.vertices.size(); ++i) {
            const uint32_t v = out.vertices[i];
            int y = static_cast<int>((v >> 17) & 0x1FF) * 2;
            if (y < mn) mn = y;
            if (y > mx) mx = y;
            if (i < out.morphY2.size() && out.morphY2[i] != kNoMorph) {
                const int targetY = static_cast<int>(out.morphY2[i]);
                if (targetY < mn) mn = targetY;
                if (targetY > mx) mx = targetY;
            }
        }
        out.minY = mn / 4;
        out.maxY = (mx + 3) / 4;
    }
    return out;
}

// Dichte-Adapter (Density-Pyramide): laufen über den gemeinsamen Span-Mesher.
// Die LOD-7-Höhenpunkte und adaptiven Zentren kommen zusätzlich aus demselben
// band-limitierten Dichte-Sampler; schwebende Strukturen behalten ihre Spans.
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
                                    const ColumnEditIndex* edits, int sourceStep,
                                    const NeighborMasks* transitionNeighbors,
                                    uint8_t transitionMask) {
    const int N = std::min(1 << (lod - 3), CS); // Zellgröße: lod4→2, 5→4, 6→8, 7→16
    // Near chunks still keep voxel data for collision and edits. Their visible
    // LOD-4..6 surface uses this same adaptive heightfield path as the far band,
    // while sourceStep is the collision lattice's lower bound. Coarser LODs
    // raise the sampling step as needed.
    const int sampleStep = std::max(N, sourceStep);
    const TerrainColumnSpansFn col = makeSpanSampler(fn, sampleStep, edits);
    const TerrainColumnSpansFn base = makeSpanSampler(fn, sampleStep, nullptr);
    const TerrainColumnSpansFn parent = makeSpanSampler(
        fn, std::max(std::min(CS, N * 2), sourceStep), edits);
    // Quantisierung nur bei lod-7-Zellweite — exakt die bisherige Bedingung (N == CS).
    return buildFarSpans(chunkX * CS, chunkZ * CS, N, CS / N, lod,
                         /*cellUnits=*/false, /*quantize=*/(N == CS), col, lib, edits,
                         (lod >= 4 && lod <= 6) ? &parent : nullptr,
                         edits ? &base : nullptr,
                         transitionNeighbors, transitionMask);
}

ChunkMeshData ChunkMesher::buildFarRegion(int regionX, int regionZ,
                                          const TerrainDensityFn& fn, const BlockLib& lib,
                                          const ColumnEditIndex* edits) {
    constexpr int RC = 8; // Zellen pro Achse = render::REGION_SIZE_CHUNKS
    const TerrainColumnSpansFn col = makeSpanSampler(fn, CS, edits); // lod-7-Semantik
    const TerrainColumnSpansFn base = makeSpanSampler(fn, CS, nullptr);
    return buildFarSpans(regionX * RC * CS, regionZ * RC * CS, CS, RC, 7,
                         /*cellUnits=*/true, /*quantize=*/true, col, lib, edits,
                         nullptr, edits ? &base : nullptr);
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
