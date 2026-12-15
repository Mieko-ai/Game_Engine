#include "GreenFloraChunkObjects.h"

#include "loading/CreateEntity.h"

#include <algorithm>
#include <cmath>

std::uint64_t GreenFloraChunkObjects::chunkKey(int chunkX, int chunkZ) {
    return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(chunkX)) << 32) |
           static_cast<std::uint32_t>(chunkZ);
}

bool GreenFloraChunkObjects::terrainChunkReady(
    int chunkX, int chunkZ, const ChunkManager& chunkManager) {
    return chunkManager.isChunkReady(chunkX, chunkZ);
}

void GreenFloraChunkObjects::update(const glm::vec3& cameraPosition,
                                    ChunkManager& chunkManager,
                                    flecs::world& world) {
    const int cameraChunkX =
        static_cast<int>(std::floor(cameraPosition.x / CHUNK_SIZE));
    const int cameraChunkZ =
        static_cast<int>(std::floor(cameraPosition.z / CHUNK_SIZE));

    // Neue Objekt-Chunks erst aktivieren, wenn ihr Terrain-Mesh bereit ist.
    for (int dz = -kObjectChunkRadius; dz <= kObjectChunkRadius; ++dz) {
        for (int dx = -kObjectChunkRadius; dx <= kObjectChunkRadius; ++dx) {
            if (std::max(std::abs(dx), std::abs(dz)) > kObjectChunkRadius)
                continue;

            const int chunkX = cameraChunkX + dx;
            const int chunkZ = cameraChunkZ + dz;
            const std::uint64_t key = chunkKey(chunkX, chunkZ);
            if (objectsByChunk_.count(key) != 0 ||
                !terrainChunkReady(chunkX, chunkZ, chunkManager))
                continue;

            loadObjectsForChunk(chunkX, chunkZ, world);
        }
    }

    // Chunks außerhalb des Objekt-Streaming-Radius geben auch ihre Flecs-
    // Entities frei. Beim erneuten Laden können sie neu bestückt werden.
    for (auto it = objectsByChunk_.begin(); it != objectsByChunk_.end();) {
        const int chunkX = static_cast<std::int32_t>(it->first >> 32);
        const int chunkZ = static_cast<std::int32_t>(it->first & 0xFFFFFFFFu);
        const int distance = std::max(std::abs(chunkX - cameraChunkX),
                                      std::abs(chunkZ - cameraChunkZ));
        if (distance > kObjectChunkRadius) {
            const std::uint64_t oldKey = it->first;
            ++it;
            unloadObjectsForChunk(oldKey);
        } else {
            ++it;
        }
    }
}

void GreenFloraChunkObjects::loadObjectsForChunk(int chunkX, int chunkZ,
                                                  flecs::world& world) {
    objectsByChunk_.try_emplace(chunkKey(chunkX, chunkZ));

    // TODO: Hier später die Objekt-Palette für diesen Chunk auswerten:
    //   - Spawnpunkte aus Seed + chunkX/chunkZ ableiten
    //   - Bäume, Pflanzen und Felsen über queueObjectForChunk laden
    //   - Positionen anhand des generierten Terrains prüfen
    (void)world;
}

void GreenFloraChunkObjects::queueObjectForChunk(
    int chunkX, int chunkZ, flecs::world& world, const std::string& assetPath,
    const glm::vec3& position, const std::string& name) {
    auto& entities = objectsByChunk_[chunkKey(chunkX, chunkZ)];
    const std::string uniqueName =
        name + "_" + std::to_string(chunkX) + "_" + std::to_string(chunkZ) +
        "_" + std::to_string(entities.size());

    entities.push_back(
        CreateEntity::load(world, assetPath, position, uniqueName));
}

void GreenFloraChunkObjects::unloadObjectsForChunk(std::uint64_t key) {
    const auto found = objectsByChunk_.find(key);
    if (found == objectsByChunk_.end())
        return;

    for (flecs::entity entity : found->second) {
        if (entity.is_alive())
            entity.destruct();
    }
    objectsByChunk_.erase(found);
}

void GreenFloraChunkObjects::unloadAll() {
    while (!objectsByChunk_.empty())
        unloadObjectsForChunk(objectsByChunk_.begin()->first);
}
