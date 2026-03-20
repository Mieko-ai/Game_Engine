#pragma once
#include <optional>
#include <vector>
#include <unordered_map>
#include <string>

#include "glm/glm.hpp"

enum class IndexType : uint8_t { U16, U32 };
struct Mesh {
    unsigned int vao = 0;
    unsigned int vbo = 0;
    unsigned int ebo = 0;
    unsigned int vboInstances=0;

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
    float localPositionX;   // -0.5 .. +0.5
    float localPositionY;
    float localPositionZ; // bei Quad bleibt 0
    float localUVx;         // 0..1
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
    int   textureLayer;
    int   useTexture;

};


using MeshID = uint32_t;
class MeshLibrary {
public:
    MeshID createMeshID(Mesh mesh, const std::string &mesh_name);

    MeshID insert_and_assign_Mesh(Mesh mesh, const std::string &mesh_name);

    // Holt ein Mesh; erstellt bei Bedarf
    static MeshID getOrCreateID(const std::string &meshName);


    static Mesh *get(const std::string &meshName);
    static Mesh *get(int id);
    // Beispiel: vordefiniertes Quad

    Mesh texture();

    static std::vector<Mesh>& getMeshes();
    static MeshID createMesh(
        const std::vector<Vertex>& vertices,
        const std::vector<uint16_t>& indices,
        bool isDynamic = false
        );
    static void modifyMesh(
        MeshID meshID,
        std::optional<std::vector<Vertex>> vertices = std::nullopt,
        std::optional<std::vector<uint16_t>> indices = std::nullopt
    );
private:
  //  static std::unordered_map<std::string, Mesh> meshes;

    static std::vector<Mesh> meshes;
    static std::unordered_map<std::string, int> names;

    static Mesh create2DQuadMesh();  // interner Helfer
    void changeCapcity(int newCapacity);
};
