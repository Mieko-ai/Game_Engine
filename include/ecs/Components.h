#pragma once
#include <string>
#include <glm/vec3.hpp>
#include "glm/fwd.hpp"
#include "glm/vec4.hpp"
#include <glm/gtc/epsilon.hpp>

#include "../Resource Manager/MeshLibrary.h"
#include "EntityManager.h"
#include "Resource Manager/ShaderLibary.h"


namespace ecs {
    // --- klassische Komponenten ---
    struct Transformation {
        glm::vec3 position{0.0f};
        glm::vec4 rotation{0.0f, 0.0f, 0.0f, 1.0f}; // keine Rotation
        glm::vec3 scale{1.0f};
    };


    struct Color {
        glm::vec4 value;

        Color() = default;

    };

    struct Name {
        std::string value;
    };

    struct UseTexture {
        bool value;
    };

    struct Mesh_key {
        MeshID value;
        bool operator==(const Mesh_key &other) const noexcept { return value == other.value; }
    };

    struct ShaderId {
        ShaderType value;
    };

    struct TextureComponent {
        int baseLayer; // Layer-Offset im Array
        int layerFromBase;
        int frameCountTotal; // wie viele Frames im ganzen Sheet
    };


    struct Animation_to_GPU {
        Entity entity;
        int layerFromBase;
    };


    struct Texture_Handle {
        int handle;
    };

    struct ShapeKey {
        enum class Type { Box, Sphere, Composite, Convex };

        Type type;
        glm::vec3 params; // Parameter (z.B. Halbextents bei Box)
        bool operator==(const ShapeKey &other) const {
            return type == other.type && params == other.params;
        }
    };

    // Kollisions-Komponente: verweist nur über Handle auf die geteilte Form
    struct Collider_key {
        ShapeKey shape;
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

        bool isGrounded = false;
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


    // Beschreibt eine einzelne Animation, z.B. "walk".
    struct AnimationClip {
        int startFrameIndex = 0; // erster Frame im SpriteSheet
        int frameCount = 0; // wie viele Frames gehören zu der Animation
        float framesPerSecond = 10.0f; // Abspielgeschwindigkeit
    };


    struct AnimationStateComponent {
        std::string currentClipName; // "walk"
        float currentTime = 0; // Sekunden seit Start der Animation


        AnimationStateComponent(std::string clipName, float time)
        : currentClipName(clipName), currentTime(time) {
        }
    };


    // Das hier hängt dann an der Entity (als Component oder als Teil von StylesheetResourses):
    struct AnimationSet {
        // Key = "idle", "walk", ...
        std::unordered_map<std::string, AnimationClip> clips;

        // Optional: welche Animation läuft standardmäßig
        std::string defaultClipName;
    };


    /*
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
    */
}
