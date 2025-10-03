
#include <stdexcept>
#include <string>
#include <unordered_map>

#include "ecs/MeshLibrary.h"
std::unordered_map<std::string, Mesh> MeshLibrary::meshes;

const Mesh& MeshLibrary::getOrCreate(const std::string& name) {
    auto it = meshes.find(name);
    if (it != meshes.end()) return it->second;

    if (name == "quad") {
        createQuad(name);
        return meshes[name];
    }

    // TODO: hier könntest du später .obj/.glb laden
    throw std::runtime_error("Mesh not found: " + name);
}

int MeshLibrary::createQuad(const std::string& name) {
    Mesh mesh = createQuadMesh();
    meshes[name] = mesh;
    return mesh.indexCount;
}
Mesh MeshLibrary::texture() {

}

Mesh MeshLibrary::createQuadMesh() {
    Mesh mesh;

    // Position + UV
    float vertices[] = {
        // x, y, z,   u, v
        -0.5f, -0.5f, 0.0f,   0.f, 0.f,
         0.5f, -0.5f, 0.0f,   1.f, 0.f,
         0.5f,  0.5f, 0.0f,   1.f, 1.f,
        -0.5f,  0.5f, 0.0f,   0.f, 1.f
    };

    unsigned int indices[] = {
        0, 1, 2,
        2, 3, 0
    };

    glGenVertexArrays(1, &mesh.vao);
    glGenBuffers(1, &mesh.vbo);
    glGenBuffers(1, &mesh.ebo);

    glBindVertexArray(mesh.vao);

    glBindBuffer(GL_ARRAY_BUFFER, mesh.vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(vertices), vertices, GL_STATIC_DRAW);

    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, mesh.ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(indices), indices, GL_STATIC_DRAW);

    // Position
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 5 * sizeof(float), (void*)0);
    // UV
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 5 * sizeof(float), (void*)(3 * sizeof(float)));

    glBindVertexArray(0);

    mesh.indexCount = 6;
    return mesh;
}
