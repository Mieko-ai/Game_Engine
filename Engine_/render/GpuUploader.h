#pragma once
#include "../resources/MeshLibary/MeshLibrary.h"
#include "../resources/MeshLibary/ModelLibrary.h"
#include "../resources/TexturLibary/TextureManager.h"
#include "render/RegionMeshStore.h"

namespace render {
    // Ressourcen von Entities vor dem Zeichnen aktualisieren. Chunk-Meshes werden
    // separat und budgetiert nach dem Entity-Pass hochgeladen.
    inline void flushNonChunkGpuUploads() {
        ModelLibrary::handleModelLoadRequests();
        MeshLibrary::handleMeshLoadRequest();
        TextureManager::processPendingUploads();
    }

    // Terrain-Meshes auf dem Renderthread verarbeiten. 0 = unbegrenzt;
    // camCX/camCZ priorisieren kameranahe Chunks, wenn das Budget nicht reicht.
    inline void flushChunkGpuUploads(size_t chunkUploadBudgetBytes = 0,
                                     int camCX = 0, int camCZ = 0) {
        ChunkMeshLibrary::handleChunkMeshUploads(chunkUploadBudgetBytes, camCX, camCZ);
        RegionMeshStore::processUploads(chunkUploadBudgetBytes, camCX, camCZ); // no-op solange disabled
    }

    // Vollständiger Flush für Setup/Preload-Pfade, die bewusst unbudgetiert sind.
    inline void flushGpuUploads(size_t chunkUploadBudgetBytes = 0, int camCX = 0, int camCZ = 0) {
        flushNonChunkGpuUploads();
        flushChunkGpuUploads(chunkUploadBudgetBytes, camCX, camCZ);
    }
}
