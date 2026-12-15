#include <cstddef>
#include <cstdint>
#include <iostream>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>
#include <glad/glad.h>

#include "GpuBufferUtils.h"
#include "MeshGenerator.h"
#include "MeshLibrary.h"

// ─── Static-Member-Speicher ────────────────────────────────────────────────

std::deque<Mesh> MeshLibrary::meshes;
std::unordered_map<std::string, MeshID> MeshLibrary::names;

std::deque<MeshRuntimeInfo> MeshLibrary::runtimeInfo;
std::unordered_map<std::string, MeshHandle> MeshLibrary::handleCache;
std::mutex MeshLibrary::meshMutex;

ThreadSafeQueue<loadMeshRequest> MeshLibrary::meshLoadRequestQueue;


// ─── Vertex-/Instanz-Layout, Buffer-Update ─────────────────────────────────

// Vertex-Layout: Position/UV/Slot sowie Skinning-Eingaben an locations 8–9.
void MeshLibrary::setupVertexLayout() {
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE,
                          sizeof(Vertex), (void *) offsetof(Vertex, position));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE,
                          sizeof(Vertex), (void *) offsetof(Vertex, uv));
    glEnableVertexAttribArray(7);
    glVertexAttribIPointer(7, 1, GL_INT, sizeof(Vertex),
                           (void *) offsetof(Vertex, textureSlot));
    glEnableVertexAttribArray(8);
    glVertexAttribIPointer(8, 4, GL_UNSIGNED_INT, sizeof(Vertex),
                           (void *) offsetof(Vertex, boneIndices));
    glEnableVertexAttribArray(9);
    glVertexAttribPointer(9, 4, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                          (void *) offsetof(Vertex, boneWeights));
}

// Instanz-Layout (location 2–6, 10–13)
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

    glEnableVertexAttribArray(10);
    glVertexAttribIPointer(10, 1, GL_INT, sizeof(Instance3D),
                           (void *) offsetof(Instance3D, bonePaletteOffset));
    glVertexAttribDivisor(10, 1);

    glEnableVertexAttribArray(11);
    glVertexAttribIPointer(11, 1, GL_INT, sizeof(Instance3D),
                           (void *) offsetof(Instance3D, bonePaletteCount));
    glVertexAttribDivisor(11, 1);

    // Vorzustand fuer die Render-Interpolation (s. Instance3D).
    glEnableVertexAttribArray(12);
    glVertexAttribPointer(12, 3, GL_FLOAT, GL_FALSE, sizeof(Instance3D),
                          (void *) offsetof(Instance3D, prevWorldPosX));
    glVertexAttribDivisor(12, 1);

    glEnableVertexAttribArray(13);
    glVertexAttribPointer(13, 4, GL_FLOAT, GL_FALSE, sizeof(Instance3D),
                          (void *) offsetof(Instance3D, prevQuatX));
    glVertexAttribDivisor(13, 1);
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


// ─── 1) Direkte API (Render-Thread) ────────────────────────────────────────

MeshID MeshLibrary::createMesh(const std::vector<Vertex> &vertices,
                               const std::vector<uint16_t> &indices,
                               bool isDynamic, std::optional<MeshID> meshID) {
    Mesh mesh;
    mesh.indexCount   = static_cast<int>(indices.size());
    mesh.indexType    = IndexType::U16;
    mesh.vboSizeBytes = vertices.size() * sizeof(Vertex);
    mesh.eboSizeBytes = indices.size() * sizeof(uint16_t);

    mesh.vao = GpuBufferUtils::createVAO();
    glBindVertexArray(mesh.vao);
    mesh.vbo = GpuBufferUtils::createVBO(vertices.data(), mesh.vboSizeBytes, isDynamic);
    mesh.ebo = GpuBufferUtils::createEBO(indices.data(), mesh.eboSizeBytes);
    setupVertexLayout();
    glBindVertexArray(0);

    std::lock_guard<std::mutex> lock(meshMutex);
    if (meshID.has_value()) {
        MeshID id = meshID.value();
        if (id >= meshes.size()) meshes.resize(id + 1);
        meshes[id] = std::move(mesh);
        return id;
    }
    MeshID id = static_cast<MeshID>(meshes.size());
    meshes.emplace_back(std::move(mesh));
    return id;
}

MeshID MeshLibrary::createMesh(const std::vector<Vertex> &vertices,
                               const std::vector<uint32_t> &indices,
                               bool isDynamic, std::optional<MeshID> meshID) {
    Mesh mesh;
    mesh.indexCount   = static_cast<int>(indices.size());
    mesh.indexType    = IndexType::U32;
    mesh.vboSizeBytes = vertices.size() * sizeof(Vertex);
    mesh.eboSizeBytes = indices.size() * sizeof(uint32_t);

    // GL-Calls brauchen kein Lock (kein Zugriff auf meshes/names).
    mesh.vao = GpuBufferUtils::createVAO();
    glBindVertexArray(mesh.vao);
    mesh.vbo = GpuBufferUtils::createVBO(vertices.data(), mesh.vboSizeBytes, isDynamic);
    mesh.ebo = GpuBufferUtils::createEBO(indices.data(), mesh.eboSizeBytes);
    setupVertexLayout();
    glBindVertexArray(0);

    std::lock_guard<std::mutex> lock(meshMutex);
    if (meshID.has_value()) {
        MeshID id = meshID.value();
        if (id >= meshes.size()) meshes.resize(id + 1);
        meshes[id] = std::move(mesh);
        return id;
    }
    MeshID id = static_cast<MeshID>(meshes.size());
    meshes.emplace_back(std::move(mesh));
    return id;
}

MeshID MeshLibrary::createInstancedMesh(const MeshData& data) {
    const MeshID id = createMesh(data.vertices, data.indices, false);
    attachInstanceLayout(id);
    return id;
}

void MeshLibrary::attachInstanceLayout(MeshID meshID) {
    Mesh *mesh = getMesh(meshID);
    if (!mesh) {
        std::cerr << "[MeshLibrary] ERROR: attachInstanceLayout - Mesh ID " << meshID << " nicht gefunden\n";
        return;
    }
    // TODO: Der Wert 100500 ist nur für Testzwecke. Durch eine bedarfsgerecht
    // wachsende oder gemeinsame Instanzbuffer-Allokation ersetzen.
    constexpr size_t kInstanceCapacity = 100500;
    glBindVertexArray(mesh->vao);
    mesh->vboInstances = GpuBufferUtils::createVBO(nullptr, kInstanceCapacity * sizeof(Instance3D), true);
    mesh->instanceVboSizeBytes = kInstanceCapacity * sizeof(Instance3D);
    setupInstanceLayout();
    glBindVertexArray(0);
}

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
        mesh->indexType = IndexType::U16;
    }

    glBindVertexArray(0);
}

MeshID MeshLibrary::getOrCreateID(const std::string &meshName) {
    {
        std::lock_guard<std::mutex> lock(meshMutex);
        if (auto it = names.find(meshName); it != names.end())
            return it->second;
    }

    // Rohdaten VOR jeder Mutation auflösen: bei unbekanntem Preset fliegt hier
    // eine Exception (aus MeshGenerator), ohne einen halb angelegten Eintrag
    // zu hinterlassen.
    MeshData data = MeshGenerator::buildPresetMeshData(meshName);
    MeshID id = createMesh(data.vertices, data.indices, false);
    attachInstanceLayout(id);

    std::lock_guard<std::mutex> lock(meshMutex);
    names.emplace(meshName, id);
    return id;
}

Mesh *MeshLibrary::getMesh(MeshID id) {
    std::lock_guard<std::mutex> lock(meshMutex);
    if (id >= meshes.size()) return nullptr;
    return &meshes[id];
}

Mesh *MeshLibrary::getMesh(const std::string &mesh_name) {
    std::lock_guard<std::mutex> lock(meshMutex);
    if (auto it = names.find(mesh_name); it != names.end())
        return &meshes[it->second];
    return nullptr;
}

std::deque<Mesh> &MeshLibrary::getMeshes() {
    return meshes;
}

// ─── 2) Async API (jeder Thread requestet, Render-Thread baut) ────────────

MeshHandle MeshLibrary::requestMesh(const std::string &meshName) {
    std::lock_guard<std::mutex> lock(meshMutex);

    // Prüfen ob Handle schon existiert
    if (auto it = handleCache.find(meshName); it != handleCache.end())
        return it->second;

    // Prüfen ob Mesh schon existiert (z.B. direkt via getOrCreateID erstellt)
    // -> Handle sofort als ready anlegen, kein Ladeauftrag nötig.
    if (auto nameIt = names.find(meshName); nameIt != names.end()) {
        MeshHandle handle = static_cast<MeshHandle>(runtimeInfo.size());
        runtimeInfo.emplace_back();
        handleCache[meshName] = handle;
        runtimeInfo[handle].meshID.store(nameIt->second, std::memory_order_release);
        runtimeInfo[handle].ready.store(true, std::memory_order_release);
        return handle;
    }

    // Preset auflösen, BEVOR irgendein State angefasst wird — bei unbekanntem
    // Namen fliegt hier eine Exception, ohne Handle-/Mesh-Leichen zurückzulassen.
    MeshData meshData = MeshGenerator::buildPresetMeshData(meshName);

    MeshHandle handle = static_cast<MeshHandle>(runtimeInfo.size());
    runtimeInfo.emplace_back();
    handleCache[meshName] = handle;

    MeshID reservedID = static_cast<MeshID>(meshes.size());
    meshes.emplace_back(); // Leeres Mesh als Platzhalter, bis handleMeshLoadRequest() es befüllt
    names.emplace(meshName, reservedID);
    runtimeInfo[handle].meshID.store(reservedID, std::memory_order_release);
    // ready bleibt false (Default)

    loadMeshRequest request;
    request.meshID = reservedID;
    request.meshData = std::move(meshData);
    meshLoadRequestQueue.push(std::move(request));

    return handle;
}

bool MeshLibrary::isMeshReady(MeshHandle handle) {
    std::lock_guard<std::mutex> lock(meshMutex);
    if (handle >= runtimeInfo.size()) return false;
    return runtimeInfo[handle].ready.load(std::memory_order_acquire);
}

MeshID MeshLibrary::getMeshIDFromHandle(MeshHandle handle) {
    std::lock_guard<std::mutex> lock(meshMutex);
    if (handle >= runtimeInfo.size()) return kInvalidMesh;
    if (!runtimeInfo[handle].ready.load(std::memory_order_acquire)) return kInvalidMesh;
    return runtimeInfo[handle].meshID.load(std::memory_order_acquire);
}

Mesh *MeshLibrary::getMeshFromHandle(MeshHandle handle) {
    std::lock_guard<std::mutex> lock(meshMutex);
    if (handle >= runtimeInfo.size()) return nullptr;
    if (!runtimeInfo[handle].ready.load(std::memory_order_acquire)) return nullptr;

    MeshID id = runtimeInfo[handle].meshID.load(std::memory_order_acquire);
    if (id >= meshes.size()) return nullptr;
    return &meshes[id];
}

void MeshLibrary::handleMeshLoadRequest() {
    std::vector<loadMeshRequest> requests;
    meshLoadRequestQueue.drain_into(requests);

    for (const auto &data : requests) {
        MeshID id = createMesh(data.meshData.vertices, data.meshData.indices,
                                false, data.meshID);
        attachInstanceLayout(id);

        // Handle als ready markieren
        std::lock_guard<std::mutex> lock(meshMutex);
        bool foundHandle = false;
        for (auto &[name, handle] : handleCache) {
            if (runtimeInfo[handle].meshID.load() == data.meshID) {
                runtimeInfo[handle].ready.store(true, std::memory_order_release);
                foundHandle = true;
                break;
            }
        }
        if (!foundHandle) {
            std::cerr << "[MeshLibrary] FEHLER: Kein Handle für meshID=" << data.meshID << "\n";
        }
    }
}
