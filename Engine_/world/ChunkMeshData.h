#pragma once
#include <vector>
#include <cstdint>

// Render-Layer (Minecraft-Stil): der Chunk wird beim Meshen in Layer-Meshes
// aufgeteilt, jeder Layer hat seine eigene Render-Technik. Die Indizes 0..2 sind
// fest verdrahtet (game.json kann nur Distanzen setzen + weitere Layer anhängen):
//   SOLID       → Opaque-Pass (wie bisher)
//   CUTOUT      → Opaque-Pass mit Alpha-discard (Textur-Pfad macht das schon)
//   TRANSPARENT → eigener Blending-Pass (Pass T, back-to-front, kein Depth-Write)
// Der Layer eines Quads steckt in den Vertex-Bits 3..0 → max. 16 Layer, und die
// Flat-Farb-Palette wird pro Layer gebankt (16 × 64 = bis zu 1024 Looks).
enum class RenderLayer : uint8_t { SOLID = 0, CUTOUT = 1, TRANSPARENT = 2 };

// 32-bit packed chunk vertex:
//   bits 31..27  x       (5 bit, 0..31)
//   bits 26..18  y       (9 bit, 0..511)
//   bits 17..13  z       (5 bit, 0..31)
//   bits 12..10  face    (3 bit: 0=+X 1=-X 2=+Y 3=-Y 4=+Z 5=-Z)
//   bits  9..4   texId   (6 bit, 0..63)   ┐ zusammen: 10-bit paletteId
//   bits  3..0   layer   (4 bit, 0..15)   ┘ = (renderLayer << 6) | texId
using ChunkVertex = uint32_t;

// texId trägt die 10-bit paletteId (Layer in den High-Bits) — die Low-6 wandern
// in die texId-Bits, die High-4 in die Layer-Bits.
inline ChunkVertex packVertex(int x, int y, int z, int face, int texId) {
    return static_cast<uint32_t>(
        ((x    & 0x1F)  << 27) |
        ((y    & 0x1FF) << 18) |
        ((z    & 0x1F)  << 13) |
        ((face & 0x7)   << 10) |
        ((texId & 0x3F) <<  4) |
        ((texId >> 6) & 0xF)
    );
}

// LOD thresholds shared by mesher (ChunkMesher) and renderer (ChunkManager::drawChunks):
//   lod 0..CHUNK_TEXTURE_MAX_LOD       → textured triangles
//   lod (CHUNK_TEXTURE_MAX_LOD+1)..8   → flat-color triangles
//   lod >= CHUNK_POINT_LOD             → flat-color point cloud
static constexpr int CHUNK_TEXTURE_MAX_LOD = 3;
static constexpr int CHUNK_POINT_LOD       = 9;

struct ChunkMeshData {
    std::vector<uint32_t> vertices;   // Opaque-Strom (SOLID + CUTOUT)
    std::vector<uint32_t> indices;
    // Transparent-Strom (Pass T) — parallel zum Opaque-Strom desselben Chunks.
    std::vector<uint32_t> verticesT;
    std::vector<uint32_t> indicesT;
    int lodLevel = 0;
    // Tight vertical bounds of the actual geometry (chunk-local Y of the lowest /
    // highest emitted vertex). Used for a tighter frustum-cull AABB than the full
    // CHUNK_HEIGHT column. Defaults describe an empty mesh.
    int minY = 0;
    int maxY = 0;
    int minYT = 0;
    int maxYT = 0;
    bool empty() const { return vertices.empty() && verticesT.empty(); }
};

// Solidity (1/0) of the neighbour chunks' blocks immediately across each of the
// 4 horizontal boundaries, captured at request time for thread-safe cross-chunk
// face culling. An empty vector means "neighbour not loaded" → treated as air.
// (v1-Vereinfachung: die Masken tragen Solidität, nicht Opazität — transparente
// Blöcke am Chunkrand können Nachbarflächen fälschlich cullen; sichtbar nur von
// innerhalb des transparenten Volumens.)
struct NeighborMasks {
    std::vector<uint8_t> pX; // [y*CHUNK_SIZE + z]  neighbour (cx+1,cz), its x=0     plane
    std::vector<uint8_t> nX; // [y*CHUNK_SIZE + z]  neighbour (cx-1,cz), its x=CS-1  plane
    std::vector<uint8_t> pZ; // [y*CHUNK_SIZE + x]  neighbour (cx,cz+1), its z=0     plane
    std::vector<uint8_t> nZ; // [y*CHUNK_SIZE + x]  neighbour (cx,cz-1), its z=CS-1  plane
};
