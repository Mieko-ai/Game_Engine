#include "ChunkMesher.h"
#include "Chunk.h"
#include <algorithm>
#include <array>

// Liefert die 10-bit paletteId: (renderLayer << 6) | textureID. packVertex
// splittet sie in die texId-Bits (Low-6) und die Layer-Bits 3..0 (High-4) —
// der Shader setzt sie wieder zusammen (Palette-Bank pro Render-Layer).
static int safeTexId(const BlockLib& lib, int blockId, int face) {
    if (blockId <= 0 || blockId >= lib.blockCount()) return 0;
    const BlockDef& d = lib.getBlockDef(blockId);
    return ((d.renderLayer & 0xF) << 6) | (d.textureID[face] & 0x3F);
}

// Render-Layer-Sicht: TRANSPARENT-Blöcke wandern in den eigenen Mesh-Strom und
// verdecken keine Nachbarflächen (Stein hinter Wasser bleibt sichtbar).
static bool transparentBlock(const BlockLib& lib, int blockId) {
    return blockId > 0 && blockId < lib.blockCount() &&
           lib.getBlockDef(blockId).renderLayer ==
               static_cast<uint8_t>(RenderLayer::TRANSPARENT);
}

static const int CS  = CHUNK_SIZE;   // 16
static const int CH  = CHUNK_HEIGHT; // 256

// Face indices matching packed vertex format
static const int FACE_PX = 0; // +X
static const int FACE_NX = 1; // -X
static const int FACE_PY = 2; // +Y
static const int FACE_NY = 3; // -Y
static const int FACE_PZ = 4; // +Z
static const int FACE_NZ = 5; // -Z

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
                                  const NeighborMasks& nb) {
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

    ChunkMeshData d;
    if      (lod >= CHUNK_POINT_LOD) d = buildPoints(*src, lib, nb);
    else if (lod >= 7)               d = buildSilhouette(*src, lib);
    else if (lod >= 4)               d = buildMerged(*src, lib, 1 << (lod - 3));
    else                             d = buildGreedy(*src, lib, lod >= 1, nb);
    d.lodLevel = lod; // exact requested lod drives render style/primitive in drawChunks

    // Tight vertical bounds from the packed vertices (y = bits 26..18). One scan
    // covers every LOD path; left at defaults for an empty mesh.
    if (!d.vertices.empty()) {
        int mn = CH, mx = 0;
        for (uint32_t v : d.vertices) {
            int y = static_cast<int>((v >> 18) & 0x1FF);
            if (y < mn) mn = y;
            if (y > mx) mx = y;
        }
        d.minY = mn;
        d.maxY = mx;
    }
    if (!d.verticesT.empty()) {
        int mn = CH, mx = 0;
        for (uint32_t v : d.verticesT) {
            int y = static_cast<int>((v >> 18) & 0x1FF);
            if (y < mn) mn = y;
            if (y > mx) mx = y;
        }
        d.minYT = mn;
        d.maxYT = mx;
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
    // Sample on a coarse grid, emit one quad per visible coarse cell face.
    // A coarse cell is solid if ANY block in its NxN footprint is solid.
    ChunkMeshData out;
    out.lodLevel = 4;

    int gridX = CS / mergeN;
    int gridZ = CS / mergeN;
    int gridY = CH / mergeN;

    auto coarseSolid = [&](int cx, int cy, int cz) -> int {
        int bx = cx * mergeN, by = cy * mergeN, bz = cz * mergeN;
        // Von OBEN nach unten scannen: der Repräsentativ-Block (→ Flat-Farbe der
        // Zelle) soll das Oberflächen-Material sein (Gras), nicht der Untergrund
        // (Erde/Stein) — sonst kippt das Merged-Band farblich weg vom Nahband.
        for (int dy = std::min(mergeN, CH - by) - 1; dy >= 0; dy--)
            for (int dz = 0; dz < mergeN && bz+dz < CS; dz++)
                for (int dx = 0; dx < mergeN && bx+dx < CS; dx++) {
                    int id = blockAt(blocks, bx+dx, by+dy, bz+dz);
                    if (id != 0) return id;
                }
        return 0;
    };

    for (int cy = 0; cy < gridY; cy++) {
        for (int cz = 0; cz < gridZ; cz++) {
            for (int cx = 0; cx < gridX; cx++) {
                int id = coarseSolid(cx, cy, cz);
                if (!id) continue;
                int texId = safeTexId(lib, id, FACE_PY);
                int wx = cx*mergeN, wy = cy*mergeN, wz = cz*mergeN;
                int nx = wx+mergeN, ny = wy+mergeN, nz = wz+mergeN;

                if (!coarseSolid(cx, cy+1, cz))
                    emitQuad(out, wx,ny,wz, nx,ny,wz, nx,ny,nz, wx,ny,nz, FACE_PY, texId);
                if (!coarseSolid(cx, cy-1, cz))
                    emitQuad(out, wx,wy,nz, nx,wy,nz, nx,wy,wz, wx,wy,wz, FACE_NY,
                             safeTexId(lib, id, FACE_NY));
                if (!coarseSolid(cx+1, cy, cz))
                    emitQuad(out, nx,wy,wz, nx,wy,nz, nx,ny,nz, nx,ny,wz, FACE_PX,
                             safeTexId(lib, id, FACE_PX));
                if (!coarseSolid(cx-1, cy, cz))
                    emitQuad(out, wx,wy,nz, wx,wy,wz, wx,ny,wz, wx,ny,nz, FACE_NX,
                             safeTexId(lib, id, FACE_NX));
                if (!coarseSolid(cx, cy, cz+1))
                    emitQuad(out, nx,wy,nz, wx,wy,nz, wx,ny,nz, nx,ny,nz, FACE_PZ,
                             safeTexId(lib, id, FACE_PZ));
                if (!coarseSolid(cx, cy, cz-1))
                    emitQuad(out, wx,wy,wz, nx,wy,wz, nx,ny,wz, wx,ny,wz, FACE_NZ,
                             safeTexId(lib, id, FACE_NZ));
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

    for (int gz = -1; gz <= C; ++gz) {
        for (int gx = -1; gx <= C; ++gx) {
            const bool ring = (gx < 0 || gx >= C || gz < 0 || gz >= C);
            int maxH = 0;
            int sub[4] = {0, 0, 0, 0}; // Spalten-Maxima je (N/2)×(N/2)-Quadrant
            const int half = N / 2;    // N >= 2 für alle Fern-LODs
            BlockId tb = 0, sb = 0;
            const int wx0 = baseX + gx * N;
            const int wz0 = baseZ + gz * N;
            for (int dz = 0; dz < N; ++dz) {
                for (int dx = 0; dx < N; ++dx) {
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
            tops[idx(gx, gz)]    = maxH;
            topBlk[idx(gx, gz)]  = tb;
            sideBlk[idx(gx, gz)] = sb ? sb : tb;
            if (ring)
                skirtFloor[idx(gx, gz)] = !tb ? 0
                    : std::min(std::min(std::min(sub[0], sub[1]), std::min(sub[2], sub[3])), CH);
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

            // Corner-Reihenfolgen wortgleich zu buildMerged (Winding CW von außen).
            emitQuad(out, x0,t,z0, x1,t,z0, x1,t,z1, x0,t,z1, FACE_PY,
                     safeTexId(lib, tb, FACE_PY));

            int nT = nbT(gx + 1, gz);
            if (nT < t) emitQuad(out, x1,nT,z0, x1,nT,z1, x1,t,z1, x1,t,z0, FACE_PX,
                                 safeTexId(lib, sb, FACE_PX));
            nT = nbT(gx - 1, gz);
            if (nT < t) emitQuad(out, x0,nT,z1, x0,nT,z0, x0,t,z0, x0,t,z1, FACE_NX,
                                 safeTexId(lib, sb, FACE_NX));
            nT = nbT(gx, gz + 1);
            if (nT < t) emitQuad(out, x1,nT,z1, x0,nT,z1, x0,t,z1, x1,t,z1, FACE_PZ,
                                 safeTexId(lib, sb, FACE_PZ));
            nT = nbT(gx, gz - 1);
            if (nT < t) emitQuad(out, x0,nT,z0, x1,nT,z0, x1,t,z0, x0,t,z0, FACE_NZ,
                                 safeTexId(lib, sb, FACE_NZ));
        }
    }

    // Enge Y-Bounds wie in build() (per-Slot-Frustum-Culling im Region-Pfad).
    if (!out.vertices.empty()) {
        int mn = CH, mx = 0;
        for (uint32_t v : out.vertices) {
            int y = static_cast<int>((v >> 18) & 0x1FF);
            if (y < mn) mn = y;
            if (y > mx) mx = y;
        }
        out.minY = mn;
        out.maxY = mx;
    }
    return out;
}

ChunkMeshData ChunkMesher::buildFarRegion(int regionX, int regionZ,
                                          const TerrainColumnFn& col, const BlockLib& lib) {
    // Fern-Region (Phase 3): wie buildFar bei lod 7 (Zelle = 16 Blöcke), aber EIN Mesh
    // für die ganze 8×8-Chunk-Region. x/z stehen in ZELL-Einheiten im Vertex (0..8,
    // passt in die 5 Bit des packed-Formats) — der Region-Shader multipliziert mit
    // uCoordScaleXZ=16; y bleibt in Blöcken. Identische ceil(maxH/16)·16-Höhen wie
    // lod-7-Chunk-Tiles → die Migrations-Überlappung ist bit-identisch (kein Z-Fight).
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

    for (int gz = -1; gz <= RC; ++gz) {
        for (int gx = -1; gx <= RC; ++gx) {
            const bool ring = (gx < 0 || gx >= RC || gz < 0 || gz >= RC);
            int maxH = 0;
            int sub[4] = {0, 0, 0, 0}; // Spalten-Maxima je 8×8-Quadrant
            constexpr int half = N / 2;
            BlockId tb = 0, sb = 0;
            const int wx0 = baseX + gx * N;
            const int wz0 = baseZ + gz * N;
            for (int dz = 0; dz < N; ++dz) {
                for (int dx = 0; dx < N; ++dx) {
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
            // EXAKTE Zell-Höhe statt ceil-16-Terrassen (Begründung s. buildFar);
            // identische Sampling-/Höhensemantik wie lod-7-Chunk-Tiles → die
            // Migrations-Überlappung bleibt bit-identisch (kein Z-Fight).
            tops[idx(gx, gz)]    = maxH;
            topBlk[idx(gx, gz)]  = tb;
            sideBlk[idx(gx, gz)] = sb ? sb : tb;
            if (ring)
                skirtFloor[idx(gx, gz)] = !tb ? 0
                    : std::min(std::min(std::min(sub[0], sub[1]), std::min(sub[2], sub[3])), CH);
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

            // Corner-Reihenfolgen wortgleich zu buildFar (Winding bleibt unter
            // positiver Skalierung erhalten).
            emitQuad(out, x0,t,z0, x1,t,z0, x1,t,z1, x0,t,z1, FACE_PY,
                     safeTexId(lib, tb, FACE_PY));

            int nT = nbT(gx + 1, gz);
            if (nT < t) emitQuad(out, x1,nT,z0, x1,nT,z1, x1,t,z1, x1,t,z0, FACE_PX,
                                 safeTexId(lib, sb, FACE_PX));
            nT = nbT(gx - 1, gz);
            if (nT < t) emitQuad(out, x0,nT,z1, x0,nT,z0, x0,t,z0, x0,t,z1, FACE_NX,
                                 safeTexId(lib, sb, FACE_NX));
            nT = nbT(gx, gz + 1);
            if (nT < t) emitQuad(out, x1,nT,z1, x0,nT,z1, x0,t,z1, x1,t,z1, FACE_PZ,
                                 safeTexId(lib, sb, FACE_PZ));
            nT = nbT(gx, gz - 1);
            if (nT < t) emitQuad(out, x0,nT,z0, x1,nT,z0, x1,t,z0, x0,t,z0, FACE_NZ,
                                 safeTexId(lib, sb, FACE_NZ));
        }
    }

    if (!out.vertices.empty()) {
        int mn = CH, mx = 0;
        for (uint32_t v : out.vertices) {
            int y = static_cast<int>((v >> 18) & 0x1FF);
            if (y < mn) mn = y;
            if (y > mx) mx = y;
        }
        out.minY = mn;
        out.maxY = mx;
    }
    return out;
}

// Dichte-Adapter (Density-Pyramide): Zellsemantik (N×N-Footprint-Max,
// ceil(maxH/N)*N-Quantisierung, +1-Ring, Skirts) bleibt wortidentisch — es läuft
// derselbe Code, nur die Spalten stammen aus densityColumn. Deren konservative
// Höhe (nie unterschätzt) erhält die Naht-Garantie Fernband über Nahband.
ChunkMeshData ChunkMesher::buildFar(int chunkX, int chunkZ, int lod,
                                    const TerrainDensityFn& fn, const BlockLib& lib) {
    const int N = std::min(1 << (lod - 3), CS); // Zellgröße wie im Spalten-Pfad
    const TerrainColumnFn col = [&fn, N](int wx, int wz) {
        return densityColumn(fn, wx, wz, N);
    };
    return buildFar(chunkX, chunkZ, lod, col, lib);
}

ChunkMeshData ChunkMesher::buildFarRegion(int regionX, int regionZ,
                                          const TerrainDensityFn& fn, const BlockLib& lib) {
    const TerrainColumnFn col = [&fn](int wx, int wz) {
        return densityColumn(fn, wx, wz, CS); // Region-Zellen = lod-7-Semantik (16er)
    };
    return buildFarRegion(regionX, regionZ, col, lib);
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
                out.vertices.push_back(packVertex(x, y, z, FACE_PY, safeTexId(lib, id, FACE_PY)));
            }
    return out;
}
