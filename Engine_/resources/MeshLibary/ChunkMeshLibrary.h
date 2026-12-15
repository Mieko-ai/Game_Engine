#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <vector>

#include "core/ThreadSafeQueue.h"
#include "world/ChunkMeshData.h"

// Eigenständiges GPU-Mesh-System fürs Terrain (nur Render-Thread). Läuft
// NICHT über MeshID/MeshHandle wie MeshLibrary, sondern über (chunkX, chunkZ)
// - komplett unabhängig von MeshLibrary, kein gegenseitiges Include nötig.

struct ChunkMeshUploadRequest {
    int chunkX   = 0;
    int chunkZ   = 0;
    int lodLevel = 0;
    int minY     = 0;   // tight vertical bounds for frustum-cull AABB
    int maxY     = 0;
    std::vector<uint32_t> vertices;
    std::vector<uint32_t> indices;
    // Transparent-Strom (Render-Layer TRANSPARENT, Pass T) — paralleler Mesh-Strom
    // desselben Chunks; nur der RegionMeshStore-Pfad zeichnet ihn.
    std::vector<uint32_t> verticesT;
    std::vector<uint32_t> indicesT;
    int minYT = 0;
    int maxYT = 0;
    // Fern-Region (Phase 3): Mesh gehört der ganzen 8×8-Region (MDI-Pool);
    // chunkX/chunkZ = Region-Eck-Chunk. Nur im RegionMeshStore-Pfad benutzt.
    bool regionTile = false;
    // Fernband-Tile (Heightmap aus der Dichtefunktion) statt echter Voxel-Chunk.
    // Unterscheidet beim Cross-Fade die Fernband-Übernahme (anderer Erzeuger,
    // anderer Look ⇒ überblenden) vom bloßen Re-Mesh desselben Chunks nach einem
    // Block-Edit (identische Quelle ⇒ sofort zeigen, nichts überblenden).
    bool farTile = false;
    // Optionale morph target heights (half-block units), parallel zu vertices.
    // 0xFFFF marks vertices that keep their original height.
    std::vector<uint16_t> morphY2;
    std::vector<uint16_t> morphY2T;
    // Optionaler Vertex-Stream: Kantenmaske fuers Rand-Overlay (ChunkEdgeMask),
    // parallel zu vertices/verticesT. Leer = keine Raender.
    std::vector<uint8_t> edgeMask;
    std::vector<uint8_t> edgeMaskT;
};

struct ChunkGpuMesh {
    unsigned vao         = 0;
    unsigned vbo         = 0;
    unsigned morphVbo    = 0;
    unsigned edgeVbo     = 0;   // Kantenmaske fuers Rand-Overlay (Attribut 3)
    unsigned ebo         = 0;
    int      indexCount  = 0;
    int      vertexCount = 0;   // for GL_POINTS draw (point-cloud LOD)
    int      chunkX     = 0;
    int      chunkZ     = 0;
    int      lodLevel   = -1;
    int      minY       = 0;    // tight vertical bounds for frustum-cull AABB
    int      maxY       = 0;
    bool     valid      = false;
    // Alpha-Einblenden beim ERSTEN Erscheinen des Chunks (glfwGetTime; 0 = fertig).
    // Pendant zu SlotAlloc::appearStart im Region-Pfad — ein Re-Mesh desselben
    // Chunks blendet NICHT erneut ein, der war ja schon sichtbar.
    double   appearStart = 0.0;
};


class ChunkMeshLibrary {
public:
    // maxBytes = Per-Frame-Upload-Budget (0 = unbegrenzt); bei knappem Budget werden
    // kameranahe Chunks (Chebyshev zu camCX/camCZ) zuerst hochgeladen, der Rest
    // bleibt bis zum nächsten Frame in der Pending-Liste.
    static void enqueueChunkMeshUpload(ChunkMeshUploadRequest req);
    static void handleChunkMeshUploads(size_t maxBytes = 0, int camCX = 0, int camCZ = 0);
    // Update-thread-readable number of queued or budget-deferred chunk uploads.
    static size_t pendingUploadCount() {
        return pendingUploadCount_.load(std::memory_order_acquire);
    }
    static ChunkGpuMesh *getChunkMesh(int cx, int cz);
    static void releaseChunkMesh(int cx, int cz);
    static const std::unordered_map<int64_t, ChunkGpuMesh> &getChunkMeshMap();

private:
    static ThreadSafeQueue<ChunkMeshUploadRequest> chunkUploadQueue_;
    static std::unordered_map<int64_t, ChunkGpuMesh> chunkMeshes_;
    // Über das Frame-Budget hinaus wartende Uploads (render thread only).
    static std::vector<ChunkMeshUploadRequest> pendingChunkUploads_;
    static std::atomic<size_t> pendingUploadCount_;

    static void deleteGpuBuffers(ChunkGpuMesh &mesh);

    static int64_t chunkKey(int cx, int cz) {
        return (static_cast<int64_t>(cx) << 32) | static_cast<uint32_t>(cz);
    }
};
