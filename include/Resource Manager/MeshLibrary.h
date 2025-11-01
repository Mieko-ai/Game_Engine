#pragma once
#include <glad/glad.h>
#include <vector>
#include <unordered_map>
#include <string>

enum class IndexType : uint8_t { U16, U32 };
struct Mesh {
    unsigned int vao = 0;
    unsigned int vbo = 0;
    unsigned int ebo = 0;
    unsigned int vboInstances=0;
    IndexType indexType = IndexType::U16; // Standard
    int indexCount = 0;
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
    float quatW;       // Quaternion rotation
    float tintR;
    float tintG;
    float tintB;
    float tintA;
    int   textureLayer;
    float _padding0;   // alignment to 16 bytes //  vl. noch animation ect.
};


using MeshID = uint32_t;
class MeshLibrary {
public:

    // Holt ein Mesh; erstellt bei Bedarf
    static MeshID getOrCreateID(const std::string &meshName);


    static const Mesh* get(const std::string& meshName);
    static const Mesh* get(int id);
    // Beispiel: vordefiniertes Quad

    Mesh texture();

    static std::vector<Mesh>& getMeshes();
    static void shutdown();

private:
  //  static std::unordered_map<std::string, Mesh> meshes;

    static std::vector<Mesh> meshes;
    static std::unordered_map<std::string, int> names;

    static Mesh create2DQuadMesh();  // interner Helfer
    void changeCapcity(int newCapacity);
    static void destroyMesh(Mesh& mesh);
};
