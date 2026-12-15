#include <algorithm>
#include <cstdlib>
#include <utility>
#include <glad/glad.h>
#define GLFW_INCLUDE_NONE   // nur glfwGetTime für die Einblend-Uhr
#include <GLFW/glfw3.h>

#include "ChunkMeshLibrary.h"
#include "GpuBufferUtils.h"
#include "render/RegionMeshStore.h"
#include "render/DrawStats.h"

ThreadSafeQueue<ChunkMeshUploadRequest>   ChunkMeshLibrary::chunkUploadQueue_;
std::unordered_map<int64_t, ChunkGpuMesh> ChunkMeshLibrary::chunkMeshes_;
std::vector<ChunkMeshUploadRequest>       ChunkMeshLibrary::pendingChunkUploads_;
std::atomic<size_t>                        ChunkMeshLibrary::pendingUploadCount_{0};

void ChunkMeshLibrary::deleteGpuBuffers(ChunkGpuMesh &mesh) {
    glDeleteVertexArrays(1, &mesh.vao);
    glDeleteBuffers(1, &mesh.vbo);
    if (mesh.morphVbo) glDeleteBuffers(1, &mesh.morphVbo);
    if (mesh.edgeVbo)  glDeleteBuffers(1, &mesh.edgeVbo);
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
    // Zeitbudget wie im Region-Pfad (s. RegionMeshStore::setUploadMsBudget):
    // der GL-Upload läuft zwangsläufig auf dem Render-Thread und synchronisiert
    // gegen laufende Draws — Bytes schätzen diese Kosten schlecht.
    const double tUploadStart = glfwGetTime();
    const double msBudget = static_cast<double>(render::RegionMeshStore::uploadMsBudget());

    size_t bytesUploaded = 0;
    size_t done = 0;
    for (; done < pendingChunkUploads_.size(); ++done) {
        if (maxBytes > 0 && done > 0 && bytesUploaded >= maxBytes) break;
        if (msBudget > 0.0 && done > 0 &&
            (glfwGetTime() - tUploadStart) * 1000.0 >= msBudget) break;
        auto& req = pendingChunkUploads_[done];
        if (req.vertices.empty()) {
            // An empty LOD result is still a real replacement: release any
            // previous opaque GPU mesh instead of keeping stale geometry on
            // screen. The legacy library has no separate transparent pass.
            const int64_t k = chunkKey(req.chunkX, req.chunkZ);
            auto it = chunkMeshes_.find(k);
            if (it != chunkMeshes_.end()) {
                if (it->second.valid) deleteGpuBuffers(it->second);
                chunkMeshes_.erase(it);
            }
            continue;
        }
        bytesUploaded += (req.vertices.size() + req.indices.size()) * sizeof(uint32_t) +
                         req.morphY2.size() * sizeof(uint16_t) +
                         req.edgeMask.size();

        int64_t k = chunkKey(req.chunkX, req.chunkZ);

        // Delete old GPU buffers if this chunk already has a mesh
        auto it = chunkMeshes_.find(k);
        const bool wasVisible = it != chunkMeshes_.end() && it->second.valid;
        if (wasVisible) {
            deleteGpuBuffers(it->second);
        }

        ChunkGpuMesh mesh;
        // Nur beim ersten Erscheinen einblenden — ein Re-Mesh (Edit/LOD) soll
        // nicht jedes Mal erneut aus dem Nebel auftauchen.
        mesh.appearStart = wasVisible ? 0.0 : glfwGetTime();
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

        if (req.morphY2.size() == req.vertices.size() && !req.morphY2.empty()) {
            mesh.morphVbo = GpuBufferUtils::createVBO(req.morphY2.data(),
                                req.morphY2.size() * sizeof(uint16_t), false);
            glBindBuffer(GL_ARRAY_BUFFER, mesh.morphVbo);
            glEnableVertexAttribArray(2);
            glVertexAttribIPointer(2, 1, GL_UNSIGNED_SHORT, sizeof(uint16_t), nullptr);
        } else if (req.lodLevel >= 3 && req.lodLevel <= 6) {
            // These LODs evaluate the morph attribute in the shader even when
            // this mesh has no safe target for a vertex (for example a mixed
            // cave/island cell at LOD 3/4/5 or the near LOD-6 representation).
            // A disabled integer attribute reads as zero, which would morph
            // those vertices toward y=0 instead of preserving their source pose.
            static std::vector<uint16_t> noMorphTargets;
            noMorphTargets.assign(req.vertices.size(), 0xFFFFu);
            mesh.morphVbo = GpuBufferUtils::createVBO(noMorphTargets.data(),
                                noMorphTargets.size() * sizeof(uint16_t), false);
            glBindBuffer(GL_ARRAY_BUFFER, mesh.morphVbo);
            glEnableVertexAttribArray(2);
            glVertexAttribIPointer(2, 1, GL_UNSIGNED_SHORT, sizeof(uint16_t), nullptr);
        } else {
            glDisableVertexAttribArray(2);
        }

        // Kantenmaske fuers Rand-Overlay (Attribut 3). Anders als beim Morph-
        // Attribut ist 0 hier der korrekte Ruhewert ("keine Kante"), ein
        // abgeschaltetes Integer-Attribut liest sich also richtig - der
        // Null-Fallback-Zweig von oben entfaellt.
        if (req.edgeMask.size() == req.vertices.size() && !req.edgeMask.empty()) {
            mesh.edgeVbo = GpuBufferUtils::createVBO(req.edgeMask.data(),
                                req.edgeMask.size(), false);
            glBindBuffer(GL_ARRAY_BUFFER, mesh.edgeVbo);
            glEnableVertexAttribArray(3);
            glVertexAttribIPointer(3, 1, GL_UNSIGNED_BYTE, sizeof(uint8_t), nullptr);
        } else {
            glDisableVertexAttribArray(3);
        }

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
