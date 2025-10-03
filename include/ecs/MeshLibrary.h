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

class MeshLibrary {
public:
    // Holt ein Mesh; erstellt bei Bedarf
    static const Mesh& getOrCreate(const std::string& name);

    // Beispiel: vordefiniertes Quad
    static int createQuad(const std::string& name);

    Mesh texture();

private:
    static std::unordered_map<std::string, Mesh> meshes;

    static Mesh createQuadMesh();  // interner Helfer
};
