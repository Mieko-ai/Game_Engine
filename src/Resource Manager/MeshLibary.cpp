#include <glad/glad.h>

#include <stdexcept>
#include <string>
#include <unordered_map>

#include "../../include/Resource Manager/MeshLibrary.h"

std::vector<Mesh> MeshLibrary::meshes;
std::unordered_map<std::string, int> MeshLibrary::names;

MeshID MeshLibrary::getOrCreateID(const std::string &mesh_name) {
    if (auto it = names.find(mesh_name); it != names.end()) {
        return it->second;
    }

    Mesh created_mesh;
    if (mesh_name == "quad") {
        created_mesh = create2DQuadMesh();
    } else if (mesh_name.rfind("obj,", 0) == 0) {
        const std::string obj_path = mesh_name.substr(4);
        (void)obj_path; // TODO: später OBJ/GLB laden
    } else {
        throw std::runtime_error("Mesh preset unbekannt: " + mesh_name);
    }

    int new_id = static_cast<int>(meshes.size());
    meshes.emplace_back(std::move(created_mesh));
    names.emplace(mesh_name, new_id);

    return new_id;
}

const Mesh *MeshLibrary::get(int id) {
    if (id < 0 || static_cast<size_t>(id) >= meshes.size()) return nullptr;
    return &meshes[id];
}

const Mesh *MeshLibrary::get(const std::string &mesh_name) {
    if (auto it = names.find(mesh_name); it != names.end()) {
        return &meshes[it->second];
    }
    return nullptr;
}

std::vector<Mesh>& MeshLibrary::getMeshes() {
    return meshes;
}

void MeshLibrary::shutdown() {
    for (auto &mesh : meshes) {
        destroyMesh(mesh);
    }
    meshes.clear();
    names.clear();
}

Mesh MeshLibrary::create2DQuadMesh() {
    Mesh mesh{};
    mesh.indexType = IndexType::U16;

    const QuadVertex quadVertices[4] = {
        {-0.5f,-0.5f, 0.0f, 0.f,0.f},
        { 0.5f,-0.5f,0.0f, 1.f,0.f},
        { 0.5f, 0.5f,0.0f, 1.f,1.f},
        {-0.5f, 0.5f, 0.0f,0.f,1.f}
    };
    const uint16_t quadIndices[6] = {0,1,2, 0,2,3};

    glGenVertexArrays(1, &mesh.vao);
    glGenBuffers(1, &mesh.vbo);
    glGenBuffers(1, &mesh.ebo);

    glBindVertexArray(mesh.vao);

    glBindBuffer(GL_ARRAY_BUFFER, mesh.vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(quadVertices), quadVertices, GL_STATIC_DRAW);

    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, mesh.ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(quadIndices), quadIndices, GL_STATIC_DRAW);

    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(QuadVertex), (void*)offsetof(QuadVertex, localPositionX));

    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(QuadVertex), (void*)offsetof(QuadVertex, localUVx));

    glGenBuffers(1, &mesh.vboInstances);
    glBindBuffer(GL_ARRAY_BUFFER, mesh.vboInstances);
    constexpr GLsizeiptr initialInstanceCapacity = static_cast<GLsizeiptr>(sizeof(Instance3D) * 64);
    glBufferData(GL_ARRAY_BUFFER, initialInstanceCapacity, nullptr, GL_STREAM_DRAW);

    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, sizeof(Instance3D), (void*)offsetof(Instance3D, worldPosX));
    glVertexAttribDivisor(2, 1);

    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 3, GL_FLOAT, GL_FALSE, sizeof(Instance3D), (void*)offsetof(Instance3D, scaleX));
    glVertexAttribDivisor(3, 1);

    glEnableVertexAttribArray(4);
    glVertexAttribPointer(4, 4, GL_FLOAT, GL_FALSE, sizeof(Instance3D), (void*)offsetof(Instance3D, quatX));
    glVertexAttribDivisor(4, 1);

    glEnableVertexAttribArray(5);
    glVertexAttribPointer(5, 4, GL_FLOAT, GL_FALSE, sizeof(Instance3D), (void*)offsetof(Instance3D, tintR));
    glVertexAttribDivisor(5, 1);

    glEnableVertexAttribArray(6);
    glVertexAttribIPointer(6, 1, GL_INT, sizeof(Instance3D), (void*)offsetof(Instance3D, textureLayer));
    glVertexAttribDivisor(6, 1);

    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    mesh.indexCount = static_cast<int>(sizeof(quadIndices) / sizeof(quadIndices[0]));
    return mesh;
}

void MeshLibrary::changeCapcity(int /*newCapacity*/) {
    // Nicht mehr verwendet – Kapazität wird dynamisch über uploadInstances verwaltet.
}

void MeshLibrary::destroyMesh(Mesh& mesh) {
    if (mesh.vboInstances) {
        glDeleteBuffers(1, &mesh.vboInstances);
        mesh.vboInstances = 0;
    }
    if (mesh.vbo) {
        glDeleteBuffers(1, &mesh.vbo);
        mesh.vbo = 0;
    }
    if (mesh.ebo) {
        glDeleteBuffers(1, &mesh.ebo);
        mesh.ebo = 0;
    }
    if (mesh.vao) {
        glDeleteVertexArrays(1, &mesh.vao);
        mesh.vao = 0;
    }
    mesh.indexCount = 0;
}
