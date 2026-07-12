#pragma once
#include <deque>
#include <mutex>
#include <optional>
#include <vector>
#include <unordered_map>
#include <string>
#include <cstdint>

#include "core/ThreadSafeQueue.h"
#include "glm/glm.hpp"
#include "world/ChunkMeshData.h"

enum class IndexType : uint8_t { U16, U32 };

struct Mesh {
    unsigned int vao = 0;
    unsigned int vbo = 0;
    unsigned int ebo = 0;
    unsigned int vboInstances = 0;

    size_t vboSizeBytes = 0;
    size_t eboSizeBytes = 0;
    size_t instanceVboSizeBytes = 0;

    IndexType indexType = IndexType::U16; // Standard
    int indexCount = 0;
};

struct Vertex {
    glm::vec3 position;
    glm::vec2 uv;
    int textureSlot = -1;  // -1 = Fallback auf Instanz-Layer
};

struct MeshData {
    std::vector<Vertex> vertices;
    std::vector<uint16_t> indices;
};

// Ein Vertex deines Basis-Quads (wird geteilt von allen Instanzen)
struct QuadVertex {
    float localPositionX; // -0.5 .. +0.5
    float localPositionY;
    float localPositionZ; // bei Quad bleibt 0
    float localUVx; // 0..1
    float localUVy;
};

struct Instance3D {
    float worldPosX;
    float worldPosY;
    float worldPosZ;
    float scaleX;
    float scaleY;
    float scaleZ;
    float quatX;
    float quatY;
    float quatZ;
    float quatW;
    float tintR;
    float tintG;
    float tintB;
    float tintA;
    int textureLayer;
    int useTexture;
};


using MeshID = uint32_t;
constexpr MeshID kInvalidMesh = -1;
using MeshHandle = uint32_t;        // mesh handle ist sicher auch wenn mesh(MeshID) noch nicht bereicht ist und wird im ecs gespeichert, meshID nicht(wird im snapshot übergeben)

#include <atomic>

struct MeshRuntimeInfo {
    std::atomic<MeshID> meshID{0};
    std::atomic<bool> ready{false};
};

struct loadMeshRequest {
    MeshID meshID = 0;
    MeshData meshData;
};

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
};

struct ChunkGpuMesh {
    unsigned vao         = 0;
    unsigned vbo         = 0;
    unsigned ebo         = 0;
    int      indexCount  = 0;
    int      vertexCount = 0;   // for GL_POINTS draw (point-cloud LOD)
    int      chunkX     = 0;
    int      chunkZ     = 0;
    int      lodLevel   = -1;
    int      minY       = 0;    // tight vertical bounds for frustum-cull AABB
    int      maxY       = 0;
    bool     valid      = false;
};


class MeshLibrary {
public:
    MeshID createMeshID(Mesh mesh, const std::string &mesh_name);

    MeshID insert_and_assign_Mesh(Mesh mesh, const std::string &mesh_name);

    MeshID getOrCreateID(const std::string &mesh_name);

    // Holt ein Mesh; erstellt bei Bedarf
 //   static MeshID getOrCreateID(const std::string &meshName);


    static Mesh *getMesh(const std::string &meshName);

    static Mesh *getMesh(int id);

    // Beispiel: vordefiniertes Quad
    static std::vector<Mesh> &getMeshes();

    static MeshID createMesh(
        const std::vector<Vertex> &vertices,
        const std::vector<uint16_t> &indices,
        bool isDynamic = false,
        std::optional<MeshID> meshID = std::nullopt
    );

    static void modifyMesh(
        MeshID meshID,
        std::optional<std::vector<Vertex> > vertices = std::nullopt,
        std::optional<std::vector<uint16_t> > indices = std::nullopt
    );

    // thread-safe API
    static MeshHandle requestMesh(const std::string& meshName);
    static bool isMeshReady(MeshHandle handle);
    //not threadSafe
    static MeshID getMeshIDFromHandle(MeshHandle handle);  // nur update
    static Mesh* getMeshFromHandle(MeshHandle handle);

    static void handleMeshLoadRequest();

    // Chunk mesh GPU path (render thread only).
    // maxBytes = Per-Frame-Upload-Budget (0 = unbegrenzt); bei knappem Budget werden
    // kameranahe Chunks (Chebyshev zu camCX/camCZ) zuerst hochgeladen, der Rest
    // bleibt bis zum nächsten Frame in der Pending-Liste.
    static void enqueueChunkMeshUpload(ChunkMeshUploadRequest req);
    static void handleChunkMeshUploads(size_t maxBytes = 0, int camCX = 0, int camCZ = 0);
    static ChunkGpuMesh* getChunkMesh(int cx, int cz);
    static void releaseChunkMesh(int cx, int cz);
    static const std::unordered_map<int64_t, ChunkGpuMesh>& getChunkMeshMap();

private:
    //  static std::unordered_map<std::string, Mesh> meshes;

    static std::vector<Mesh> meshes;
    static std::unordered_map<std::string, int> names;

    static Mesh create2DQuadMesh(); // interner Helfer
    Mesh createCube();

    static void giveMeshInstanceLayout(MeshID mesh_id);

    void changeCapcity(int newCapacity);

    static std::deque<MeshRuntimeInfo> runtimeInfo;
    static std::unordered_map<std::string, MeshHandle> handleCache;
    static std::mutex meshMutex;

    static ThreadSafeQueue<loadMeshRequest>          meshLoadRequestQueue;
    static ThreadSafeQueue<ChunkMeshUploadRequest>   chunkUploadQueue_;
    static std::unordered_map<int64_t, ChunkGpuMesh> chunkMeshes_;
    // Über das Frame-Budget hinaus wartende Uploads (render thread only).
    static std::vector<ChunkMeshUploadRequest>       pendingChunkUploads_;

    static int64_t chunkKey(int cx, int cz) {
        return (static_cast<int64_t>(cx) << 32) | static_cast<uint32_t>(cz);
    }

    // Low-level GPU helpers
    static unsigned int createVAO();
    static unsigned int createVBO(const void* data, size_t sizeBytes, bool isDynamic);
    static unsigned int createEBO(const void* data, size_t sizeBytes);
    static void   setupVertexLayout();
    static void   setupInstanceLayout();
    static void   updateBuffer(unsigned int target, unsigned int buffer,
                               const void* data, size_t newSize, size_t oldSize);
};
