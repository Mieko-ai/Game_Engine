#include <algorithm>
#include <cstdint>
#include <cstdlib>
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

ThreadSafeQueue<loadMeshRequest>          MeshLibrary::meshLoadRequestQueue;
ThreadSafeQueue<ChunkMeshUploadRequest>   MeshLibrary::chunkUploadQueue_;
std::unordered_map<int64_t, ChunkGpuMesh> MeshLibrary::chunkMeshes_;
std::vector<ChunkMeshUploadRequest>       MeshLibrary::pendingChunkUploads_;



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
    } else if (mesh_name == "cube") {
        created_mesh = createCube();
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

// Vertex-Layout für Basis-Vertices (location 0: pos, 1: uv, 7: textureSlot)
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
        {glm::vec3(-0.5f, -0.5f, 0.0f), glm::vec2(0.0f, 0.0f), -1},
        {glm::vec3( 0.5f, -0.5f, 0.0f), glm::vec2(1.0f, 0.0f), -1},
        {glm::vec3( 0.5f,  0.5f, 0.0f), glm::vec2(1.0f, 1.0f), -1},
        {glm::vec3(-0.5f,  0.5f, 0.0f), glm::vec2(0.0f, 1.0f), -1},
    };
    const std::vector<uint16_t> indices = {0, 1, 2, 0, 2, 3};
    MeshData mesh_data;
    mesh_data.vertices = vertices;
    mesh_data.indices = indices;
    return mesh_data;
}

MeshData meshDataCube() {
    const std::vector<Vertex> vertices = {
        // Front (+Z) → Slot 0
        {glm::vec3(-0.5f, -0.5f,  0.5f), glm::vec2(0.0f, 0.0f), 0},
        {glm::vec3( 0.5f, -0.5f,  0.5f), glm::vec2(1.0f, 0.0f), 0},
        {glm::vec3( 0.5f,  0.5f,  0.5f), glm::vec2(1.0f, 1.0f), 0},
        {glm::vec3(-0.5f,  0.5f,  0.5f), glm::vec2(0.0f, 1.0f), 0},

        // Back (-Z) → Slot 1
        {glm::vec3( 0.5f, -0.5f, -0.5f), glm::vec2(0.0f, 0.0f), 1},
        {glm::vec3(-0.5f, -0.5f, -0.5f), glm::vec2(1.0f, 0.0f), 1},
        {glm::vec3(-0.5f,  0.5f, -0.5f), glm::vec2(1.0f, 1.0f), 1},
        {glm::vec3( 0.5f,  0.5f, -0.5f), glm::vec2(0.0f, 1.0f), 1},

        // Left (-X) → Slot 2
        {glm::vec3(-0.5f, -0.5f, -0.5f), glm::vec2(0.0f, 0.0f), 2},
        {glm::vec3(-0.5f, -0.5f,  0.5f), glm::vec2(1.0f, 0.0f), 2},
        {glm::vec3(-0.5f,  0.5f,  0.5f), glm::vec2(1.0f, 1.0f), 2},
        {glm::vec3(-0.5f,  0.5f, -0.5f), glm::vec2(0.0f, 1.0f), 2},

        // Right (+X) → Slot 3
        {glm::vec3( 0.5f, -0.5f,  0.5f), glm::vec2(0.0f, 0.0f), 3},
        {glm::vec3( 0.5f, -0.5f, -0.5f), glm::vec2(1.0f, 0.0f), 3},
        {glm::vec3( 0.5f,  0.5f, -0.5f), glm::vec2(1.0f, 1.0f), 3},
        {glm::vec3( 0.5f,  0.5f,  0.5f), glm::vec2(0.0f, 1.0f), 3},

        // Top (+Y) → Slot 4
        {glm::vec3(-0.5f,  0.5f,  0.5f), glm::vec2(0.0f, 0.0f), 4},
        {glm::vec3( 0.5f,  0.5f,  0.5f), glm::vec2(1.0f, 0.0f), 4},
        {glm::vec3( 0.5f,  0.5f, -0.5f), glm::vec2(1.0f, 1.0f), 4},
        {glm::vec3(-0.5f,  0.5f, -0.5f), glm::vec2(0.0f, 1.0f), 4},

        // Bottom (-Y) → Slot 5
        {glm::vec3(-0.5f, -0.5f, -0.5f), glm::vec2(0.0f, 0.0f), 5},
        {glm::vec3( 0.5f, -0.5f, -0.5f), glm::vec2(1.0f, 0.0f), 5},
        {glm::vec3( 0.5f, -0.5f,  0.5f), glm::vec2(1.0f, 1.0f), 5},
        {glm::vec3(-0.5f, -0.5f,  0.5f), glm::vec2(0.0f, 1.0f), 5},
    };

    const std::vector<uint16_t> indices = {
         0,  1,  2,  0,  2,  3,   // Front
         4,  5,  6,  4,  6,  7,   // Back
         8,  9, 10,  8, 10, 11,   // Left
        12, 13, 14, 12, 14, 15,   // Right
        16, 17, 18, 16, 18, 19,   // Top
        20, 21, 22, 20, 22, 23,   // Bottom
    };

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

// ─── createCube ──────────────────────────────────────────────────────────

Mesh MeshLibrary::createCube() {

    MeshData data = meshDataCube();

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


// ─── Chunk mesh GPU upload (render thread only) ──────────────────────────

void MeshLibrary::enqueueChunkMeshUpload(ChunkMeshUploadRequest req) {
    chunkUploadQueue_.push(std::move(req));
}

void MeshLibrary::handleChunkMeshUploads(size_t maxBytes, int camCX, int camCZ) {
    // Neue Ergebnisse in die persistente Pending-Liste übernehmen. Dedup per
    // Chunk-Key — das neueste Mesh eines Chunks gewinnt, ältere sind obsolet
    // (sonst würde derselbe Chunk mehrfach hochgeladen).
    {
        std::vector<ChunkMeshUploadRequest> reqs;
        chunkUploadQueue_.drain_into(reqs);
        for (auto& req : reqs) {
            bool replaced = false;
            for (auto& p : pendingChunkUploads_) {
                if (p.chunkX == req.chunkX && p.chunkZ == req.chunkZ) {
                    p = std::move(req);
                    replaced = true;
                    break;
                }
            }
            if (!replaced) pendingChunkUploads_.push_back(std::move(req));
        }
    }
    if (pendingChunkUploads_.empty()) return;

    // Nah vor fern: bei knappem Budget zuerst die Chunks um die Kamera
    // (priorisiert damit automatisch auch Edits in Spielernähe).
    auto cheb = [camCX, camCZ](const ChunkMeshUploadRequest& r) {
        return std::max(std::abs(r.chunkX - camCX), std::abs(r.chunkZ - camCZ));
    };
    std::sort(pendingChunkUploads_.begin(), pendingChunkUploads_.end(),
              [&cheb](const ChunkMeshUploadRequest& a, const ChunkMeshUploadRequest& b) {
                  return cheb(a) < cheb(b);
              });

    // Byte-Budget pro Frame gegen Upload-Spikes. Immer mindestens 1 Upload,
    // damit ein einzelnes Mesh über dem Budget nicht dauerhaft verhungert.
    size_t bytesUploaded = 0;
    size_t done = 0;
    for (; done < pendingChunkUploads_.size(); ++done) {
        if (maxBytes > 0 && done > 0 && bytesUploaded >= maxBytes) break;
        auto& req = pendingChunkUploads_[done];
        if (req.vertices.empty()) continue;
        bytesUploaded += (req.vertices.size() + req.indices.size()) * sizeof(uint32_t);

        int64_t k = chunkKey(req.chunkX, req.chunkZ);

        // Delete old GPU buffers if this chunk already has a mesh
        auto it = chunkMeshes_.find(k);
        if (it != chunkMeshes_.end() && it->second.valid) {
            glDeleteVertexArrays(1, &it->second.vao);
            glDeleteBuffers(1, &it->second.vbo);
            glDeleteBuffers(1, &it->second.ebo);
        }

        ChunkGpuMesh mesh;
        mesh.chunkX      = req.chunkX;
        mesh.chunkZ      = req.chunkZ;
        mesh.lodLevel    = req.lodLevel;
        mesh.minY        = req.minY;
        mesh.maxY        = req.maxY;
        mesh.indexCount  = static_cast<int>(req.indices.size());
        mesh.vertexCount = static_cast<int>(req.vertices.size());

        mesh.vao = createVAO();
        glBindVertexArray(mesh.vao);

        // VBO: packed uint32 vertices
        mesh.vbo = createVBO(req.vertices.data(),
                             req.vertices.size() * sizeof(uint32_t), false);
        glEnableVertexAttribArray(0);
        glVertexAttribIPointer(0, 1, GL_UNSIGNED_INT, sizeof(uint32_t), nullptr);

        // EBO: uint32 indices (large chunk meshes can exceed 65535 verts).
        // Point-cloud LOD has no indices → drawn via glDrawArrays(GL_POINTS).
        if (!req.indices.empty())
            mesh.ebo = createEBO(req.indices.data(),
                                 req.indices.size() * sizeof(uint32_t));

        glBindVertexArray(0);
        mesh.valid = true;
        chunkMeshes_[k] = mesh;
    }

    // Hochgeladene Einträge entfernen; der Rest wartet aufs nächste Frame.
    pendingChunkUploads_.erase(pendingChunkUploads_.begin(),
                               pendingChunkUploads_.begin() + static_cast<std::ptrdiff_t>(done));
}

ChunkGpuMesh* MeshLibrary::getChunkMesh(int cx, int cz) {
    auto it = chunkMeshes_.find(chunkKey(cx, cz));
    if (it == chunkMeshes_.end() || !it->second.valid) return nullptr;
    return &it->second;
}

const std::unordered_map<int64_t, ChunkGpuMesh>& MeshLibrary::getChunkMeshMap() {
    return chunkMeshes_;
}

void MeshLibrary::releaseChunkMesh(int cx, int cz) {
    auto it = chunkMeshes_.find(chunkKey(cx, cz));
    if (it == chunkMeshes_.end()) return;
    if (it->second.valid) {
        glDeleteVertexArrays(1, &it->second.vao);
        glDeleteBuffers(1, &it->second.vbo);
        glDeleteBuffers(1, &it->second.ebo);
    }
    chunkMeshes_.erase(it);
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
        } else if (meshName == "cube") {
            mesh_data = meshDataCube();
        } else if (meshName.rfind("obj,", 0) == 0) {
            // "obj,<pfad-zum-obj>"
            const std::string obj_path = meshName.substr(4);
            // TODO: .obj/.glb laden
        } else {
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