#include <stdexcept>
#include <string>
#include <unordered_map>

#include "../../include/Resource Manager/MeshLibrary.h"
//std::unordered_map<std::string, Mesh> MeshLibrary::meshes;

std::vector<Mesh> MeshLibrary::meshes;
std::unordered_map<std::string, int> MeshLibrary::names;

MeshID MeshLibrary::getOrCreateID(const std::string &mesh_name) {

    // 1) Schon vorhanden? -> direkt ID zurückgeben
    if (auto it = names.find(mesh_name); it != names.end())
        return it->second;

    // 2) Mesh erzeugen (noch NICHT in names eintragen!)
    Mesh created_mesh;
    if (mesh_name == "quad") {
        created_mesh = create2DQuadMesh();
    } else if (mesh_name.rfind("obj,", 0) == 0) {
        // "obj,<pfad-zum-obj>"
        const std::string obj_path = mesh_name.substr(4);
        // TODO: hier könntest du später .obj/.glb ladn
        // //   created_mesh = loadObjMesh(obj_path);
    } else {
        // Unbekannter Name -> KEIN Eintrag in names hinterlassen
        throw std::runtime_error("Mesh preset unbekannt: " + mesh_name);
    }

    // 3) Konsistent eintragen: erst Mesh anhängen, dann Name->ID mappen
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
    if (auto it = names.find(mesh_name); it != names.end())
        return &meshes[it->second];
    return nullptr;
}

std::vector<Mesh>& MeshLibrary::getMeshes() {
    return meshes;
}



Mesh MeshLibrary::create2DQuadMesh() {
    Mesh mesh;

    // Position + UV
    float vertices[] = {
        // x, y, z,   u, v
        -0.5f, -0.5f, 0.0f, 0.f, 0.f,
        0.5f, -0.5f, 0.0f, 1.f, 0.f,
        0.5f, 0.5f, 0.0f, 1.f, 1.f,
        -0.5f, 0.5f, 0.0f, 0.f, 1.f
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
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 5 * sizeof(float), (void *) 0);
    // UV
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 5 * sizeof(float), (void *) (3 * sizeof(float)));

    glBindVertexArray(0);

    mesh.indexCount = 6;
    return mesh;
}
