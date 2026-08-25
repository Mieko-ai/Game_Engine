#pragma once
#include "../resources/MeshLibary/MeshLibrary.h"
#include "../resources/TexturLibary/TextureManager.h"
#include "render/RegionMeshStore.h"

namespace render {
    // Draint die thread-safe Mesh- und Textur-Upload-Queues.
    // Muss jeden Frame auf dem OpenGL-Render-Thread aufgerufen werden.
    // chunkUploadBudgetBytes begrenzt die Chunk-Uploads pro Frame (0 = unbegrenzt);
    // camCX/camCZ priorisieren kameranahe Chunks, wenn das Budget nicht reicht.
    inline void flushGpuUploads(size_t chunkUploadBudgetBytes = 0, int camCX = 0, int camCZ = 0) {
        MeshLibrary::handleMeshLoadRequest();
        ChunkMeshLibrary::handleChunkMeshUploads(chunkUploadBudgetBytes, camCX, camCZ);
        RegionMeshStore::processUploads(chunkUploadBudgetBytes, camCX, camCZ); // no-op solange disabled
        TextureManager::processPendingUploads();
    }
}
