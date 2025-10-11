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

using MeshID = uint16_t; //todo bis zu 65 536 meshes
class MeshLibrary {
public:

    // Holt ein Mesh; erstellt bei Bedarf
    static MeshID& getOrCreateID(const std::string& meshName);


    static const Mesh* get(const std::string& meshName);
    static const Mesh* get(MeshID id);
    // Beispiel: vordefiniertes Quad
    static void createQuad(MeshID);

    Mesh texture();

private:
  //  static std::unordered_map<std::string, Mesh> meshes;

    static std::vector<Mesh> meshes;
    static std::unordered_map<std::string, MeshID> names;

    static Mesh createQuadMesh();  // interner Helfer
};
