#pragma once
#include <deque>
#include <mutex>
#include <optional>
#include <vector>
#include <unordered_map>
#include <string>

#include "core/ThreadSafeQueue.h"
#include "glm/glm.hpp"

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
using MeshHandle = uint32_t;

#include <atomic>

struct MeshRuntimeInfo {
    std::atomic<MeshID> meshID{0};
    std::atomic<bool> ready{false};
};

struct loadMeshRequest {
    MeshID meshID = 0;
    MeshData meshData;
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
    static MeshID getMeshIDFromHandle(MeshHandle handle);
    static Mesh* getMeshFromHandle(MeshHandle handle);

    static void handleMeshLoadRequest();

private:
    //  static std::unordered_map<std::string, Mesh> meshes;

    static std::vector<Mesh> meshes;
    static std::unordered_map<std::string, int> names;

    static Mesh create2DQuadMesh(); // interner Helfer
    static void giveMeshInstanceLayout(MeshID mesh_id);

    void changeCapcity(int newCapacity);

    static std::deque<MeshRuntimeInfo> runtimeInfo;
    static std::unordered_map<std::string, MeshHandle> handleCache;
    static std::mutex meshMutex;

    static ThreadSafeQueue<loadMeshRequest> meshLoadRequestQueue;


    // Low-level GPU helpers
    static unsigned int createVAO();
    static unsigned int createVBO(const void* data, size_t sizeBytes, bool isDynamic);
    static unsigned int createEBO(const void* data, size_t sizeBytes);
    static void   setupVertexLayout();
    static void   setupInstanceLayout();
    static void   updateBuffer(unsigned int target, unsigned int buffer,
                               const void* data, size_t newSize, size_t oldSize);
};
