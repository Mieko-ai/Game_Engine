#pragma once
#include <vector>
#include <cstdint>
#include "Block_Data.h" // BlockId (Nachbar-ID-Ebenen in NeighborMasks)

// Render-Layer (Minecraft-Stil): der Chunk wird beim Meshen in Layer-Meshes
// aufgeteilt, jeder Layer hat seine eigene Render-Technik. Die Indizes 0..2 sind
// fest verdrahtet (game.json kann nur Distanzen setzen + weitere Layer anhängen):
//   SOLID       → Opaque-Pass (wie bisher)
//   CUTOUT      → Opaque-Pass mit Alpha-discard (Textur-Pfad macht das schon)
//   TRANSPARENT → eigener Blending-Pass (Pass T, back-to-front, kein Depth-Write)
// Der Layer eines Quads steckt in den Vertex-Bits 1..0 → max. 4 Layer, und die
// Flat-Farb-Palette wird pro Layer gebankt (4 × 64 = bis zu 256 Looks).
enum class RenderLayer : uint8_t { SOLID = 0, CUTOUT = 1, TRANSPARENT = 2 };

// 32-bit packed chunk vertex. Positions are expressed in half-block units. This
// lets blockVolume describe each of the 2×2×2 subvoxels without a larger VBO:
//   bits 31..26  x2      (6 bit, 0..63; world position = x2 / 2)
//   bits 25..17  y2      (9 bit, 0..511; world position = y2 / 2)
//   bits 16..11  z2      (6 bit, 0..63; world position = z2 / 2)
//   bits 10..8   face    (3 bit: 0=+X 1=-X 2=+Y 3=-Y 4=+Z 5=-Z; 6=adaptive +Y)
//   bits  7..2   texId   (6 bit, 0..63)   ┐ zusammen: 8-bit paletteId
//   bits  1..0   layer   (2 bit, 0..3)    ┘ = (renderLayer << 6) | texId
// Four render layers are sufficient for the engine's SOLID/CUTOUT/TRANSPARENT
// layers and free the two coordinate bits required by half-block geometry.
using ChunkVertex = uint32_t;

// texId trägt die 8-bit paletteId (Layer in den High-Bits) — die Low-6 wandern
// in die texId-Bits, die High-2 in die Layer-Bits.
inline ChunkVertex packVertex(int x2, int y2, int z2, int face, int texId) {
    return static_cast<uint32_t>(
        ((x2   & 0x3F)  << 26) |
        ((y2   & 0x1FF) << 17) |
        ((z2   & 0x3F)  << 11) |
        ((face & 0x7)   <<  8) |
        ((texId & 0x3F) <<  2) |
        ((texId >> 6) & 0x3)
    );
}

// Rand-Overlay: Kantenmaske pro Quad, in den UV-ACHSEN DER FLAECHE (nicht in
// Weltachsen). Ein Bit steht fuer "die Flaeche endet an dieser Kante", also
// zeichne dort den Overlay-Rand. Welche Weltrichtung U/V sind, legt der
// Vertex-Shader fest (chunk_region_vert.glsl, vUV-Zuweisung):
//   +Y/-Y/adaptiv : U = +X, V = +Z
//   +X/-X         : U = +Z, V = +Y
//   +Z/-Z         : U = +X, V = +Y
// Warum ein eigener Per-Vertex-Strom und keine Vertex-Bits: packVertex belegt
// alle 32 Bit. Warum ueberhaupt per Vertex: Greedy-Merge liefert Quads ueber
// viele Bloecke und MultiDraw batcht viele Chunks - ein Uniform reicht nicht.
// Der Mesher keyt den Merge zusaetzlich nach dieser Maske; dadurch ist sie ueber
// jedes Quad konstant und ein gesetztes U-Bit erzwingt automatisch Breite 1.
enum ChunkEdgeMask : uint8_t {
    EDGE_NEG_U = 1u << 0,
    EDGE_POS_U = 1u << 1,
    EDGE_NEG_V = 1u << 2,
    EDGE_POS_V = 1u << 3
};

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
    // Optionaler Vertex-Stream: Zielhöhe für das Fern-Geomorphing in Viertel-
    // Blöcken. Die höhere Präzision hält adaptive LOD-Flächen am Elternmesh.
    // 0xFFFF bedeutet: diesen Vertex nicht morphen. Parallel zu
    // vertices/verticesT; aktuell LOD-4/5-Übergänge und adaptive LOD-4/5/6-Flächen.
    std::vector<uint16_t> morphY2;
    std::vector<uint16_t> morphY2T;
    // Optionaler Vertex-Stream: Kantenmaske fuers Rand-Overlay (s. ChunkEdgeMask),
    // parallel zu vertices/verticesT. LEER = keine Raender (kein Blocktyp der Welt
    // traegt ein Overlay, oder das LOD liegt ausserhalb des texturierten Bands) -
    // der Upload-Pfad schiebt dann Nullen hoch, der Shader zeichnet nichts.
    std::vector<uint8_t> edgeMask;
    std::vector<uint8_t> edgeMaskT;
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

// blockVolume mask of the neighbour blocks immediately across each of the four
// horizontal boundaries, captured at request time for thread-safe cross-chunk
// face culling. An empty vector means "neighbour not loaded" → treated as air.
// A non-zero mask remains truthy for the regular full-block mesher; buildVolume
// additionally tests the individual matching subvoxel bit.
struct NeighborMasks {
    std::vector<uint8_t> pX; // [y*CHUNK_SIZE + z]  neighbour (cx+1,cz), its x=0     plane
    std::vector<uint8_t> nX; // [y*CHUNK_SIZE + z]  neighbour (cx-1,cz), its x=CS-1  plane
    std::vector<uint8_t> pZ; // [y*CHUNK_SIZE + x]  neighbour (cx,cz+1), its z=0     plane
    std::vector<uint8_t> nZ; // [y*CHUNK_SIZE + x]  neighbour (cx,cz-1), its z=CS-1  plane

    // Block-IDs derselben vier Randebenen, gleiche Indizierung. Die Masken oben
    // kennen nur Soliditaet; das Rand-Overlay verbindet aber nur GLEICHE
    // Blocktypen und braucht ueber der Chunkgrenze deshalb die ID. Werden nur
    // befuellt, wenn die Welt ueberhaupt ein Overlay benutzt (BlockLib::anyOverlay) -
    // sonst bleiben sie leer und kosten nichts. Leer = Nachbar unbekannt/nicht
    // geladen -> wie bei den Masken als Luft behandelt.
    std::vector<BlockId> idPX;
    std::vector<BlockId> idNX;
    std::vector<BlockId> idPZ;
    std::vector<BlockId> idNZ;
};

// Faces where a coarser adaptive terrain mesh borders a finer voxel chunk and
// needs a small transition wall. Bits use the current chunk's outward faces.
enum TerrainTransitionFace : uint8_t {
    TERRAIN_TRANSITION_NX = 1u << 0,
    TERRAIN_TRANSITION_PX = 1u << 1,
    TERRAIN_TRANSITION_NZ = 1u << 2,
    TERRAIN_TRANSITION_PZ = 1u << 3
};
