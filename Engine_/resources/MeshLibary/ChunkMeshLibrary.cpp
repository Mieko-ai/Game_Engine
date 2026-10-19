#include <algorithm>
#include <cstdlib>
#include <utility>
#include <glad/glad.h>

#include "ChunkMeshLibrary.h"
#include "GpuBufferUtils.h"

ThreadSafeQueue<ChunkMeshUploadRequest>   ChunkMeshLibrary::chunkUploadQueue_;
std::unordered_map<int64_t, ChunkGpuMesh> ChunkMeshLibrary::chunkMeshes_;
std::vector<ChunkMeshUploadRequest>       ChunkMeshLibrary::pendingChunkUploads_;
std::atomic<size_t>                        ChunkMeshLibrary::pendingUploadCount_{0};

void ChunkMeshLibrary::deleteGpuBuffers(ChunkGpuMesh &mesh) {
    glDeleteVertexArrays(1, &mesh.vao);
    glDeleteBuffers(1, &mesh.vbo);
    glDeleteBuffers(1, &mesh.ebo);
}

void ChunkMeshLibrary::enqueueChunkMeshUpload(ChunkMeshUploadRequest req) {
    pendingUploadCount_.fetch_add(1, std::memory_order_release);
    chunkUploadQueue_.push(std::move(req));
}

void ChunkMeshLibrary::handleChunkMeshUploads(size_t maxBytes, int camCX, int camCZ) {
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
                    // The incoming request replaces one already-counted upload.
                    pendingUploadCount_.fetch_sub(1, std::memory_order_acq_rel);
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
            deleteGpuBuffers(it->second);
        }

        ChunkGpuMesh mesh;
        mesh.chunkX      = req.chunkX;
        mesh.chunkZ      = req.chunkZ;
        mesh.lodLevel    = req.lodLevel;
        mesh.minY        = req.minY;
        mesh.maxY        = req.maxY;
        mesh.indexCount  = static_cast<int>(req.indices.size());
        mesh.vertexCount = static_cast<int>(req.vertices.size());

        mesh.vao = GpuBufferUtils::createVAO();
        glBindVertexArray(mesh.vao);

        // VBO: packed uint32 vertices
        mesh.vbo = GpuBufferUtils::createVBO(req.vertices.data(),
                             req.vertices.size() * sizeof(uint32_t), false);
        glEnableVertexAttribArray(0);
        glVertexAttribIPointer(0, 1, GL_UNSIGNED_INT, sizeof(uint32_t), nullptr);

        // EBO: uint32 indices (large chunk meshes can exceed 65535 verts).
        // Point-cloud LOD has no indices → drawn via glDrawArrays(GL_POINTS).
        if (!req.indices.empty())
            mesh.ebo = GpuBufferUtils::createEBO(req.indices.data(),
                                 req.indices.size() * sizeof(uint32_t));

        glBindVertexArray(0);
        mesh.valid = true;
        chunkMeshes_[k] = mesh;
    }

    // Hochgeladene Einträge entfernen; der Rest wartet aufs nächste Frame.
    pendingChunkUploads_.erase(pendingChunkUploads_.begin(),
                               pendingChunkUploads_.begin() + static_cast<std::ptrdiff_t>(done));
    if (done > 0)
        pendingUploadCount_.fetch_sub(done, std::memory_order_acq_rel);
}

ChunkGpuMesh* ChunkMeshLibrary::getChunkMesh(int cx, int cz) {
    auto it = chunkMeshes_.find(chunkKey(cx, cz));
    if (it == chunkMeshes_.end() || !it->second.valid) return nullptr;
    return &it->second;
}

const std::unordered_map<int64_t, ChunkGpuMesh>& ChunkMeshLibrary::getChunkMeshMap() {
    return chunkMeshes_;
}

void ChunkMeshLibrary::releaseChunkMesh(int cx, int cz) {
    auto it = chunkMeshes_.find(chunkKey(cx, cz));
    if (it == chunkMeshes_.end()) return;
    if (it->second.valid) {
        deleteGpuBuffers(it->second);
    }
    chunkMeshes_.erase(it);
}
