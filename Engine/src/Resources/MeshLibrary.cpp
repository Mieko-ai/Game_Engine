#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>
#include <glad/glad.h>

#include "MeshLibrary.h"


std::vector<Mesh> MeshLibrary::meshes;
std::unordered_map<std::string, int> MeshLibrary::names;

MeshID MeshLibrary::createMeshID(Mesh mesh, const std::string &mesh_name) {
    if (auto it = names.find(mesh_name); it != names.end())
        return it->second;

    int new_id = static_cast<int>(meshes.size());
    meshes.emplace_back(std::move(mesh));
    names.emplace(mesh_name, new_id);
    return new_id;
}

MeshID MeshLibrary::insert_and_assign_Mesh(Mesh mesh, const std::string &mesh_name) {
    int new_id;
    if (auto it = names.find(mesh_name); it != names.end())
        return new_id = static_cast<int>(it->second);
    else new_id = static_cast<int>(meshes.size());
    meshes.emplace_back(std::move(mesh));
    names.emplace(mesh_name, new_id);
    return new_id;
}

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


Mesh *MeshLibrary::get(int id) {
    if (id < 0 || static_cast<size_t>(id) >= meshes.size()) return nullptr;
    return &meshes[id];
}

Mesh *MeshLibrary::get(const std::string &mesh_name) {
    if (auto it = names.find(mesh_name); it != names.end())
        return &meshes[it->second];
    return nullptr;
}

std::vector<Mesh> &MeshLibrary::getMeshes() {
    return meshes;
}

MeshID MeshLibrary::createMesh(const std::vector<Vertex> &vertices, const std::vector<uint16_t> &indices,
                               bool isDynamic) {
    Mesh mesh;
    mesh.indexCount = static_cast<int>(indices.size());
    mesh.indexType = IndexType::U16;

    // VAO
    glGenVertexArrays(1, &mesh.vao);
    glBindVertexArray(mesh.vao);

    // VBO (Vertices)
    glGenBuffers(1, &mesh.vbo);
    glBindBuffer(GL_ARRAY_BUFFER, mesh.vbo);
    size_t vboSize = vertices.size() * sizeof(Vertex);
    glBufferData(
        GL_ARRAY_BUFFER,
        vboSize,
        vertices.data(),
        isDynamic ? GL_DYNAMIC_DRAW : GL_STATIC_DRAW
    );
    mesh.vboSizeBytes = vboSize;

    // EBO (Indices)
    glGenBuffers(1, &mesh.ebo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, mesh.ebo);
    size_t eboSize = indices.size() * sizeof(uint16_t);

    glBufferData(
        GL_ELEMENT_ARRAY_BUFFER,
        eboSize,
        indices.data(),
        GL_STATIC_DRAW
    );
    mesh.eboSizeBytes = eboSize;

    // Vertex-Layout
    glEnableVertexAttribArray(0); // Position
    glVertexAttribPointer(
        0, 3, GL_FLOAT, GL_FALSE,
        sizeof(Vertex),
        (void *) offsetof(Vertex, position)
    );

    glEnableVertexAttribArray(1); // UV
    glVertexAttribPointer(
        1, 2, GL_FLOAT, GL_FALSE,
        sizeof(Vertex),
        (void *) offsetof(Vertex, uv)
    );

    glBindVertexArray(0);
    int new_id = static_cast<int>(meshes.size());
    meshes.emplace_back(std::move(mesh));
    return new_id;
}

void updateVertexBuffer(
    unsigned int vertexBufferObject,
    const Vertex* vertexData,
    size_t newSizeBytes,
    size_t oldSizeBytes
) {
    glBindBuffer(GL_ARRAY_BUFFER, vertexBufferObject);

    if (newSizeBytes <= oldSizeBytes) {
        glBufferData(GL_ARRAY_BUFFER, newSizeBytes, nullptr, GL_DYNAMIC_DRAW);
        glBufferSubData(GL_ARRAY_BUFFER, 0, newSizeBytes, vertexData);
    } else {
        glBufferData(GL_ARRAY_BUFFER, newSizeBytes, vertexData, GL_DYNAMIC_DRAW);
    }
}

void checkGLError(const char* operation) {
    GLenum error;
    while ((error = glGetError()) != GL_NO_ERROR) {
        std::cerr << "OpenGL Error after " << operation
                  << ": 0x" << std::hex << error << std::dec << std::endl;
    }
}

void updateIndexBuffer(
    unsigned int elementBufferObject,
    const uint16_t* indexData,
    size_t newSizeBytes,
    size_t oldSizeBytes
) {


    if (elementBufferObject == 0) {
        std::cerr << "ERROR: EBO is 0 (uninitialized or deleted)" << std::endl;
        return;
    }

    if (!glIsBuffer(elementBufferObject)) {
        std::cerr << "ERROR: EBO " << elementBufferObject
                  << " is not a valid buffer object" << std::endl;
        return;
    }

    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, elementBufferObject);
   // checkGLError("glBindBuffer(EBO)");

    if (newSizeBytes <= oldSizeBytes) {
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, newSizeBytes, nullptr, GL_DYNAMIC_DRAW);
        glBufferSubData(GL_ELEMENT_ARRAY_BUFFER, 0, newSizeBytes, indexData);
    } else {
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, newSizeBytes, indexData, GL_DYNAMIC_DRAW);
    }
}





void MeshLibrary::modifyMesh(
    MeshID meshID,
    std::optional<std::vector<Vertex> > vertices,
    std::optional<std::vector<uint16_t> > indices
) {
    Mesh *mesh = get(meshID);
    if (mesh == nullptr) {
        std::cerr << "ERROR: Mesh ID " << meshID << " not found" << std::endl;
        return;
    }

    if (vertices && !glIsBuffer(mesh->vbo)) {
        std::cerr << "ERROR: VBO " << mesh->vbo << " is invalid!" << std::endl;
        return;
    }

    if (indices && !glIsBuffer(mesh->ebo)) {
        std::cerr << "ERROR: EBO " << mesh->ebo << " is invalid!" << std::endl;
        return;
    }
    glBindVertexArray(mesh->vao);


    if (vertices) {
        updateVertexBuffer(
            mesh->vbo,
            vertices->data(),
            vertices->size() * sizeof(Vertex),
            mesh->vboSizeBytes
        );
        mesh->vboSizeBytes = vertices->size() * sizeof(Vertex);
    }

    if (indices) {
        updateIndexBuffer(
            mesh->ebo,
            indices->data(),
            indices->size() * sizeof(uint16_t),
            mesh->eboSizeBytes
        );
        mesh->eboSizeBytes = indices->size() * sizeof(uint16_t);
        mesh->indexCount = static_cast<int>(indices->size());

    }
    glBindVertexArray(0);

}


Mesh MeshLibrary::create2DQuadMesh() {
    // --- Mesh-VBO (statisch): Quad mit 6 Indizes ---
    const std::vector<Vertex> vertices = {
        {glm::vec3(-0.5f, -0.5f, 0.0f), glm::vec2(0.0f, 0.0f)},
        {glm::vec3(0.5f, -0.5f, 0.0f), glm::vec2(1.0f, 0.0f)},
        {glm::vec3(0.5f, 0.5f, 0.0f), glm::vec2(1.0f, 1.0f)},
        {glm::vec3(-0.5f, 0.5f, 0.0f), glm::vec2(0.0f, 1.0f)}
    };

    const std::vector<uint16_t> quadIndices = {0, 1, 2, 0, 2, 3};


    MeshID mesh_id = createMesh(vertices, quadIndices, false);
    Mesh *mesh = get(mesh_id);

    glBindVertexArray(mesh->vao);
    // --- Instance-VBO (dynamisch): pro Sprite unterschiedliche Werte ---
    glGenBuffers(1, &mesh->vboInstances);
    //Todo instacevbo
    glBindBuffer(GL_ARRAY_BUFFER, mesh->vboInstances);
    size_t instanceVboSize = 100500 * sizeof(Instance3D); //Todo maxInstanceCount
    glBufferData(GL_ARRAY_BUFFER, instanceVboSize, nullptr, GL_STREAM_DRAW);

    // Per-Instance Attribute an das VAO binden:
    // location 2: worldPos (vec3)
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, sizeof(Instance3D), (void *) offsetof(Instance3D, worldPosX));
    glVertexAttribDivisor(2, 1);

    // location 3: scale (vec3)
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 3, GL_FLOAT, GL_FALSE, sizeof(Instance3D), (void *) offsetof(Instance3D, scaleX));
    glVertexAttribDivisor(3, 1);

    // location 4: rotation (vec3)
    glEnableVertexAttribArray(4);
    glVertexAttribPointer(4, 4, GL_FLOAT, GL_FALSE, sizeof(Instance3D), (void *) offsetof(Instance3D, quatX));
    glVertexAttribDivisor(4, 1);

    // location 5: tint (vec4)
    glEnableVertexAttribArray(5);
    glVertexAttribPointer(5, 4, GL_FLOAT, GL_FALSE, sizeof(Instance3D), (void *) offsetof(Instance3D, tintR));
    glVertexAttribDivisor(5, 1);

    // location 6: textureLayer (int)
    glEnableVertexAttribArray(6);
    glVertexAttribIPointer(6, 1, GL_INT, sizeof(Instance3D), (void *) offsetof(Instance3D, textureLayer));
    glVertexAttribDivisor(6, 1);


    glBindVertexArray(0);

    mesh->indexCount = 6;
    return *mesh;
}

void MeshLibrary::changeCapcity(int newCapacity) {
    /*
    // einmalig oder wenn Kapazität geändert:
    glBindBuffer(GL_ARRAY_BUFFER, meshRef.vboInstances);
    glBufferData(GL_ARRAY_BUFFER, capacityInBytes, nullptr, GL_STREAM_DRAW); // orphan

    // pro Frame, solange byteSize <= capacityInBytes:
    glBufferSubData(GL_ARRAY_BUFFER, 0, byteSize, instanceStagingBuffer.data());
*/
}
