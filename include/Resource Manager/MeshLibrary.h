#pragma once
#include <glad/glad.h>
#include <vector>
#include <unordered_map>
#include <string>

struct Mesh {
    unsigned int vao = 0;
    unsigned int vbo = 0;
    unsigned int ebo = 0;
    int indexCount = 0;
};

using MeshID = uint32_t;
class MeshLibrary {
public:

    // Holt ein Mesh; erstellt bei Bedarf
    static MeshID getOrCreateID(const std::string &meshName);


    static const Mesh* get(const std::string& meshName);
    static const Mesh* get(int id);
    // Beispiel: vordefiniertes Quad
    static void createQuad(int);

    Mesh texture();

    static std::vector<Mesh>& getMeshes();

private:
  //  static std::unordered_map<std::string, Mesh> meshes;

    static std::vector<Mesh> meshes;
    static std::unordered_map<std::string, int> names;

    static Mesh create2DQuadMesh();  // interner Helfer
};
