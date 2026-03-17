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
// MeshLibrary.cpp

std::deque<MeshRuntimeInfo> MeshLibrary::runtimeInfo;
std::unordered_map<std::string, MeshHandle> MeshLibrary::handleCache;
std::mutex MeshLibrary::meshMutex;

ThreadSafeQueue<loadMeshRequest> MeshLibrary::meshLoadRequestQueue;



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
         return new_id;
    new_id = static_cast<int>(meshes.size());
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

Mesh *MeshLibrary::getMesh(int id) {
    std::lock_guard<std::mutex> lock(meshMutex);
    if (id < 0 || static_cast<size_t>(id) >= meshes.size()) return nullptr;
    return &meshes[id];
}

Mesh *MeshLibrary::getMesh(const std::string &mesh_name) {
    std::lock_guard<std::mutex> lock(meshMutex);
    //Get Mesh sollte im Idealfall nicht benutzt werden → Pointer kann ungültig werden, sobald der Lock freigegeben wird
    if (auto it = names.find(mesh_name); it != names.end())
        return &meshes[it->second];
    return nullptr;
}

std::vector<Mesh> &MeshLibrary::getMeshes() {
    return meshes;
}

// ─── Low-level GPU helpers ────────────────────────────────────────────────

GLuint MeshLibrary::createVAO() {
    GLuint vao;
    glGenVertexArrays(1, &vao);
    return vao;
}

GLuint MeshLibrary::createVBO(const void *data, size_t sizeBytes, bool isDynamic) {
    GLuint vbo;
    glGenBuffers(1, &vbo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeBytes, data,
                 isDynamic ? GL_DYNAMIC_DRAW : GL_STATIC_DRAW);
    return vbo;
}

GLuint MeshLibrary::createEBO(const void *data, size_t sizeBytes) {
    GLuint ebo;
    glGenBuffers(1, &ebo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeBytes, data, GL_STATIC_DRAW);
    return ebo;
}

// Vertex-Layout für Basis-Vertices (location 0: pos, 1: uv)
void MeshLibrary::setupVertexLayout() {
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE,
                          sizeof(Vertex), (void *) offsetof(Vertex, position));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE,
                          sizeof(Vertex), (void *) offsetof(Vertex, uv));
}

// Instanz-Layout (location 2–6)
void MeshLibrary::setupInstanceLayout() {
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, sizeof(Instance3D),
                          (void *) offsetof(Instance3D, worldPosX));
    glVertexAttribDivisor(2, 1);

    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 3, GL_FLOAT, GL_FALSE, sizeof(Instance3D),
                          (void *) offsetof(Instance3D, scaleX));
    glVertexAttribDivisor(3, 1);

    glEnableVertexAttribArray(4);
    glVertexAttribPointer(4, 4, GL_FLOAT, GL_FALSE, sizeof(Instance3D),
                          (void *) offsetof(Instance3D, quatX));
    glVertexAttribDivisor(4, 1);

    glEnableVertexAttribArray(5);
    glVertexAttribPointer(5, 4, GL_FLOAT, GL_FALSE, sizeof(Instance3D),
                          (void *) offsetof(Instance3D, tintR));
    glVertexAttribDivisor(5, 1);

    glEnableVertexAttribArray(6);
    glVertexAttribIPointer(6, 1, GL_INT, sizeof(Instance3D),
                           (void *) offsetof(Instance3D, textureLayer));
    glVertexAttribDivisor(6, 1);
}

// Einheitliche Buffer-Update-Logik für VBO und EBO
void MeshLibrary::updateBuffer(GLenum target, GLuint buffer,
                               const void *data, size_t newSize, size_t oldSize) {
    glBindBuffer(target, buffer);
    if (newSize <= oldSize) {
        glBufferData(target, newSize, nullptr, GL_DYNAMIC_DRAW); // orphan
        glBufferSubData(target, 0, newSize, data);
    } else {
        glBufferData(target, newSize, data, GL_DYNAMIC_DRAW);
    }
}


// ─── createMesh ──────────────────────────────────────────────────────────

MeshID MeshLibrary::createMesh(const std::vector<Vertex> &vertices,
                               const std::vector<uint16_t> &indices,
                               bool isDynamic, std::optional<MeshID> meshID) {
    Mesh mesh;
    mesh.indexCount = static_cast<int>(indices.size());
    mesh.indexType = IndexType::U16;
    mesh.vboSizeBytes = vertices.size() * sizeof(Vertex);
    mesh.eboSizeBytes = indices.size() * sizeof(uint16_t);

    mesh.vao = createVAO();
    glBindVertexArray(mesh.vao);

    mesh.vbo = createVBO(vertices.data(), mesh.vboSizeBytes, isDynamic);
    mesh.ebo = createEBO(indices.data(), mesh.eboSizeBytes);
    setupVertexLayout();

    glBindVertexArray(0);


    int new_id;
    if (meshID.has_value()) {
        new_id = meshID.value();
    } else {
        new_id = static_cast<int>(meshes.size());
    }
    meshes.emplace_back(std::move(mesh));
    return new_id;
}

MeshData meshData2DQuad() {
    const std::vector<Vertex> vertices = {
        {glm::vec3(-0.5f, -0.5f, 0.0f), glm::vec2(0.0f, 0.0f)},
        {glm::vec3(0.5f, -0.5f, 0.0f), glm::vec2(1.0f, 0.0f)},
        {glm::vec3(0.5f, 0.5f, 0.0f), glm::vec2(1.0f, 1.0f)},
        {glm::vec3(-0.5f, 0.5f, 0.0f), glm::vec2(0.0f, 1.0f)},
    };
    const std::vector<uint16_t> indices = {0, 1, 2, 0, 2, 3};
    MeshData mesh_data;
    mesh_data.vertices = vertices;
    mesh_data.indices = indices;
    return mesh_data;
}
// ─── create2DQuadMesh ────────────────────────────────────────────────────

Mesh MeshLibrary::create2DQuadMesh() {

    MeshData data = meshData2DQuad();

    MeshID mesh_id = createMesh(data.vertices, data.indices, false);
    Mesh *mesh = getMesh(mesh_id);

    // Instance-VBO anhängen
    glBindVertexArray(mesh->vao);
    mesh->vboInstances = createVBO(nullptr, 100500 * sizeof(Instance3D), true);
    // createVBO bindet GL_ARRAY_BUFFER bereits — Layout direkt aufrufen
    setupInstanceLayout();
    glBindVertexArray(0);

    return *mesh;
}

void MeshLibrary::giveMeshInstanceLayout(MeshID mesh_id){
    Mesh *mesh = getMesh(mesh_id);

    // Instance-VBO anhängen
    glBindVertexArray(mesh->vao);
    mesh->vboInstances = createVBO(nullptr, 100500 * sizeof(Instance3D), true);
    // createVBO bindet GL_ARRAY_BUFFER bereits — Layout direkt aufrufen
    setupInstanceLayout();
    glBindVertexArray(0);
}
// ─── modifyMesh ──────────────────────────────────────────────────────────

void MeshLibrary::modifyMesh(MeshID meshID,
                             std::optional<std::vector<Vertex> > vertices,
                             std::optional<std::vector<uint16_t> > indices) {
    Mesh *mesh = getMesh(meshID);
    if (!mesh) {
        std::cerr << "ERROR: Mesh ID " << meshID << " not found\n";
        return;
    }
    if (vertices && !glIsBuffer(mesh->vbo)) {
        std::cerr << "ERROR: VBO " << mesh->vbo << " is invalid!\n";
        return;
    }
    if (indices && !glIsBuffer(mesh->ebo)) {
        std::cerr << "ERROR: EBO " << mesh->ebo << " is invalid!\n";
        return;
    }

    glBindVertexArray(mesh->vao);

    if (vertices) {
        size_t newSize = vertices->size() * sizeof(Vertex);
        updateBuffer(GL_ARRAY_BUFFER, mesh->vbo,
                     vertices->data(), newSize, mesh->vboSizeBytes);
        mesh->vboSizeBytes = newSize;
    }
    if (indices) {
        size_t newSize = indices->size() * sizeof(uint16_t);
        updateBuffer(GL_ELEMENT_ARRAY_BUFFER, mesh->ebo,
                     indices->data(), newSize, mesh->eboSizeBytes);
        mesh->eboSizeBytes = newSize;
        mesh->indexCount = static_cast<int>(indices->size());
    }

    glBindVertexArray(0);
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


MeshHandle MeshLibrary::requestMesh(const std::string &meshName) {
    std::lock_guard<std::mutex> lock(meshMutex);

    // Prüfen ob Handle schon existiert
    auto it = handleCache.find(meshName);
    if (it != handleCache.end()) {
        return it->second;
    }

    // Neuen Handle erstellen
    MeshHandle handle = static_cast<MeshHandle>(runtimeInfo.size());
    runtimeInfo.emplace_back(); // Default-Konstruktor nutzen
    handleCache[meshName] = handle;

    // Prüfen ob Mesh schon existiert
    auto nameIt = names.find(meshName);
    if (nameIt != names.end()) {
        // Mesh existiert bereits
        runtimeInfo[handle].meshID.store(nameIt->second, std::memory_order_release);
        runtimeInfo[handle].ready.store(true, std::memory_order_release);
        return handle;
    }
    // Sonst: MeshID reservieren, aber ready=false lassen
    MeshID reservedID = static_cast<MeshID>(meshes.size());
    meshes.emplace_back(); // Leeres Mesh als Platzhalter
    names.emplace(meshName, reservedID);

    runtimeInfo[handle].meshID.store(reservedID, std::memory_order_release);
    // ready bleibt false (Default)
    loadMeshRequest request;
    request.meshID = reservedID; {
        MeshData mesh_data;
        if (meshName == "quad") {
            mesh_data = meshData2DQuad();
        } else if (meshName.rfind("obj,", 0) == 0) {
            // "obj,<pfad-zum-obj>"
            const std::string obj_path = meshName.substr(4);
            // TODO: hier könntest du später .obj/.glb ladn
            // //   created_mesh = loadObjMesh(obj_path);
        } else {
            // Unbekannter Name -> KEIN Eintrag in names hinterlassen
            throw std::runtime_error("Mesh preset unbekannt: " + meshName);
        }
        request.meshData = mesh_data;
    }

    meshLoadRequestQueue.push(request);
    return handle;
}

bool MeshLibrary::isMeshReady(MeshHandle handle) {
    std::lock_guard<std::mutex> lock(meshMutex);
    if (handle < 0 || handle >= runtimeInfo.size()) return false;
    return runtimeInfo[handle].ready.load(std::memory_order_acquire);
}

MeshID MeshLibrary::getMeshIDFromHandle(MeshHandle handle) {
    std::lock_guard<std::mutex> lock(meshMutex);
    if (handle < 0 || handle >= runtimeInfo.size()) return kInvalidMesh;
    if (!runtimeInfo[handle].ready.load(std::memory_order_acquire)) return kInvalidMesh;
    return runtimeInfo[handle].meshID.load(std::memory_order_acquire);
}

Mesh *MeshLibrary::getMeshFromHandle(MeshHandle handle) {
    std::lock_guard<std::mutex> lock(meshMutex);
    if (handle < 0 || handle >= runtimeInfo.size()) return nullptr;
    if (!runtimeInfo[handle].ready.load(std::memory_order_acquire)) return nullptr;

    MeshID id = runtimeInfo[handle].meshID.load(std::memory_order_acquire);
    if (id >= meshes.size()) return nullptr;
    return &meshes[id];
}

void MeshLibrary::handleMeshLoadRequest() {
    std::vector<loadMeshRequest> load_mesh_requests;
    meshLoadRequestQueue.drain_into(load_mesh_requests);



    for (const auto &data: load_mesh_requests) {


        // Direkt in den reservierten Slot schreiben statt createMesh zu nutzen
        Mesh mesh;
        mesh.indexCount   = static_cast<int>(data.meshData.indices.size());
        mesh.indexType    = IndexType::U16;
        mesh.vboSizeBytes = data.meshData.vertices.size() * sizeof(Vertex);
        mesh.eboSizeBytes = data.meshData.indices.size() * sizeof(uint16_t);

        mesh.vao = createVAO();
        glBindVertexArray(mesh.vao);
        mesh.vbo = createVBO(data.meshData.vertices.data(), mesh.vboSizeBytes, false);
        mesh.ebo = createEBO(data.meshData.indices.data(), mesh.eboSizeBytes);
        setupVertexLayout();
        mesh.vboInstances = createVBO(nullptr, 100500 * sizeof(Instance3D), true);
        setupInstanceLayout();
        glBindVertexArray(0);

        // In reservierten Slot schreiben
        {
            std::lock_guard<std::mutex> lock(meshMutex);
            if (data.meshID < meshes.size()) {
                meshes[data.meshID] = std::move(mesh);
            } else {
            }
        }

        // Handle als ready markieren
        bool foundHandle = false;
        {
            std::lock_guard<std::mutex> lock(meshMutex);
            for (auto& [name, handle] : handleCache) {
                if (runtimeInfo[handle].meshID.load() == data.meshID) {
                    runtimeInfo[handle].ready.store(true, std::memory_order_release);

                    foundHandle = true;
                    break;
                }
            }
        }
        if (!foundHandle) {
            std::cerr << "[MeshLibrary] FEHLER: Kein Handle für meshID=" << data.meshID << "\n";
        }
    }
}