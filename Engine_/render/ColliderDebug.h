#pragma once

#include <atomic>
#include <cstdint>

#include <glm/vec3.hpp>

enum ColliderDebugType : uint8_t {
    COLLIDER_DEBUG_SOLID     = 1u << 0,
    COLLIDER_DEBUG_HITBOX    = 1u << 1,
    COLLIDER_DEBUG_ATTACKBOX = 1u << 2,
    COLLIDER_DEBUG_TRIGGER   = 1u << 3
};

enum class ColliderDebugCategory : uint8_t {
    Entity,
    Terrain
};

struct ColliderDebugBox {
    glm::vec3 center{0.0f};
    glm::vec3 size{1.0f};
    uint8_t types = 0;
    ColliderDebugCategory category = ColliderDebugCategory::Entity;
};

namespace colliderDebugSettings {
    inline std::atomic<uint8_t> visibleEntityTypes{0};
    inline std::atomic<bool> showTerrain{false};
    inline std::atomic<int> terrainRadius{8};
}
