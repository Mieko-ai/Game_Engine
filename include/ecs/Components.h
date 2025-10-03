#pragma once
#include <string>
#include <glm/vec3.hpp>
#include "SheredPool.h"
#include "glm/fwd.hpp"
#include "glm/vec4.hpp"
#include "glm/vector_relational.hpp"
#include <glm/gtc/epsilon.hpp>


namespace ecs {
    // --- klassische Komponenten ---
    struct Transformation {
        glm::vec3 position{0.0f};
        glm::vec3 rotation{0.0f};
        glm::vec3 scale{1.0f};
    };


    struct Color {
        glm::vec4 value;
    };

    struct Texture {
        int value;
    };

    struct Name {
        std::string value;
    };

    struct UseTexture {
        bool value;
    };

    struct MeshId {
        int value;
    };

    struct ShaderId {
        int value;
    };

    // --- deduplizierte Komponenten: nur Handle tragen ---
    struct MeshHandle {
        Handle value{kInvalidHandle};
    };

    struct ShaderHandle {
        Handle value{kInvalidHandle};
    };


    // --- Formen-Schlüssel: Box (halfExtents) oder Sphere (radius in x)
    struct ShapeKey {
        enum class Type : uint8_t { Box = 0, Sphere = 1 } type{Type::Box};

        glm::vec3 params{0.5f}; // Box: halfExtents; Sphere: radius = params.x

        bool operator==(const ShapeKey &o) const noexcept {
            return type == o.type && glm::all(glm::epsilonEqual(params, o.params, 1e-6f));
        }
    };

    // Hash für ShapeKey, damit SharedPool<ShapeKey> funktioniert
    struct ShapeKeyHasher {
        size_t operator()(const ShapeKey &k) const noexcept {
            // sehr einfacher Hash; für Production ruhig besser machen
            size_t h = std::hash<uint8_t>{}(static_cast<uint8_t>(k.type));
            auto mix = [&](float f) {
                // bit-cast float -> size_t-ish
                return std::hash<uint32_t>{}(*reinterpret_cast<const uint32_t *>(&f));
            };
            h ^= (mix(k.params.x) + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2));
            h ^= (mix(k.params.y) + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2));
            h ^= (mix(k.params.z) + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2));
            return h;
        }
    };

    // Kollisions-Komponente: verweist nur über Handle auf die geteilte Form
    struct Collider {
        Handle shape{kInvalidHandle}; // Handle in SharedPool<ShapeKey>
        glm::vec3 localOffset{0.0f}; // einfacher Versatz
    };

    // Rigidbody ist strikt „wertartig“ (keine Zeiger), damit SparseSet swap-pop-freundlich bleibt.
    struct Rigidbody {
        float mass = 1.0f; // <=0 => statisch
        float invMass = 1.0f; // abgeleitet; bei statisch 0
        float linearDamping = 0.02f; // 0..1 (klein = wenig Dämpfung pro Schritt)
        bool useGravity = true;
        glm::vec3 velocity{0.0f};
        glm::vec3 forceAccum{0.0f}; // pro Schritt gesammelte Kräfte

        static Rigidbody Dynamic(float m = 1.0f) {
            Rigidbody rb;
            rb.mass = m;
            rb.invMass = (m > 0.0f ? 1.0f / m : 0.0f);
            return rb;
        }

        static Rigidbody Static() {
            Rigidbody rb;
            rb.mass = 0.0f;
            rb.invMass = 0.0f;
            rb.useGravity = false;
            return rb;
        }

        void setMass(float m) {
            mass = m;
            invMass = (m > 0.0f ? 1.0f / m : 0.0f);
        }
    };


    // --- Beispiel-Key für Mesh-Deduplikation ---
    struct MeshKey {
        std::string filePath;
        int submeshIndex = 0;
        uint32_t flags = 0;

        bool operator==(const MeshKey &rhs) const noexcept {
            return submeshIndex == rhs.submeshIndex
                   && flags == rhs.flags
                   && filePath == rhs.filePath;
        }
    };
} // namespace ecs

// Hash für MeshKey
namespace std {
    template<>
    struct hash<ecs::MeshKey> {
        size_t operator()(ecs::MeshKey const &k) const noexcept {
            size_t h1 = std::hash<std::string>()(k.filePath);
            size_t h2 = std::hash<int>()(k.submeshIndex);
            size_t h3 = std::hash<uint32_t>()(k.flags);
            // simple kombinierte Hash-Funktion
            size_t seed = h1;
            seed ^= h2 + 0x9e3779b97f4a7c15ULL + (seed << 6) + (seed >> 2);
            seed ^= h3 + 0x9e3779b97f4a7c15ULL + (seed << 6) + (seed >> 2);
            return seed;
        }
    };
}
