#pragma once

#include "world/ChunkManager.h"

#include <flecs.h>
#include <glm/vec3.hpp>

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

// Verwaltet Flecs-Objekte chunkweise unabhängig von der GreenFlora-Weltklasse.
class GreenFloraChunkObjects {
public:
    void update(const glm::vec3& cameraPosition, ChunkManager& chunkManager,
                flecs::world& world);
    void unloadAll();

private:
    static constexpr int kObjectChunkRadius = 8;

    // Jede Liste enthält nur Objekte, die zu genau diesem Terrain-Chunk gehören.
    std::unordered_map<std::uint64_t, std::vector<flecs::entity>> objectsByChunk_;

    static std::uint64_t chunkKey(int chunkX, int chunkZ);
    static bool terrainChunkReady(int chunkX, int chunkZ,
                                  const ChunkManager& chunkManager);
    void loadObjectsForChunk(int chunkX, int chunkZ, flecs::world& world);
    void queueObjectForChunk(int chunkX, int chunkZ, flecs::world& world,
                             const std::string& assetPath,
                             const glm::vec3& position, const std::string& name);
    void unloadObjectsForChunk(std::uint64_t key);
};
