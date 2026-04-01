#pragma once
#include <stack>
#include <string>
#include <variant>
#include <vector>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include "../../Engine/src/Ecs/EntityManager.h"
#include "glm/fwd.hpp"

#include "../../Engine/src/Resources/MeshLibrary.h"
#include "../../Engine/src/Resources/ShaderLibary.h"
#include "glm/detail/type_quat.hpp"
#include "Resources/TextureManager.h"

enum class ColliderType {
    Solid, // Wand/Objekt blockiert
    Trigger, // löst Events aus
    Hitbox, // kann Schaden empfangen
    Attackbox // verursacht Schaden
};

enum CollisionLayer : uint32_t {
    LAYER_PLAYER = 1 << 0, // 0001
    LAYER_ENTITY = 1 << 1, // 0010
    LAYER_WALL = 1 << 2, // 0100
    LAYER_PROJECTILE = 1 << 3, // 1000
};


struct Sphere {
    float radius = 0.0f;
    glm::vec3 offset = glm::vec3(0.0f);
};

struct Box {
    glm::vec3 length = glm::vec3(0.0f); // volle Größe (width, height, depth)
    glm::vec3 offset = glm::vec3(0.0f);
};

struct CollisionEvent {
    Entity entityA;
    Entity entityB;
    glm::vec3 normal;
    float penetration;
};


enum MovemtenType : uint32_t {
};


namespace ecs {
    // --- klassische Komponenten ---
    struct Transformation {
        glm::vec3 position{0.0f};
        glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f}; // Identität
        glm::vec3 scale{1.0f};
    };


    struct Color {
        glm::vec4 value;

        Color() = default;
    };

    struct CollisionBody {
        ColliderType colliderType;

        uint32_t layer;
        uint32_t mask;
        std::vector<Box> boxes;
        std::vector<Sphere> spheres;
        CollisionBody() = default;
        CollisionBody(uint32_t layer, uint32_t mask, ColliderType colliderType) {
            this->colliderType = colliderType;
            this->layer = layer;
            this->mask = mask;
        };
    };

    struct Group {
        std::string value;
    };
    struct NameTag {
        std::string name;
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
        TextureHandle handle;
    };




    struct Parent {
        Entity parent;
    };
    // Rigidbody ist strikt „wertartig“ (keine Zeiger), damit SparseSet swap-pop-freundlich bleibt.
    struct Rigidbody {
        float mass = 1.0f; // <=0 => statisch
        float invMass = 0.0f; // abgeleitet; bei statisch 0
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

    struct PhysicsMaterial {
        float restitution = 0.0f; // 0..1
        float friction = 0.5f; // 0..1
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
        std::unordered_map<std::string, AnimationClip> clips;
        std::string defaultClipName;

        // ✅ Aktueller Zustand
        std::string currentClipName;     // "walk"
        float currentTime = 0.0f;        // Sekunden seit Start der Animation
    };


    // ─────────────────────────────────────────────────────────────────────────
    //  Behavior-Komponenten
    // ─────────────────────────────────────────────────────────────────────────

    enum class BehaviorType { None, Patrol, Interactable, EventListener, Chase, FollowPoint };

    struct PatrolBehavior {
        float speed    = 1.0f;
        float waitTime = 0.0f;
        bool  loop     = true;
        std::vector<glm::vec2> waypoints;

        int   currentIndex = 0;
        float waitTimer    = 0.0f;
        int   direction    = 1;


    };

    struct InteractableBehavior {
        float       radius    = 2.0f;
        std::string prompt;
        std::string onInteract;
    };

    struct EventListenerBehavior {
        std::string listenFor;
        std::string onReceive;
    };

    struct ChaseBehavior {
        float speed        = 3.0f;
        float range        = 10.0f;
        float stopDistance = 1.0f;
        Entity targetEntity = 0;
    };

    struct FollowPointBehaviour{
        glm::vec3 chasePoint;
    };

    using BehaviorData = std::variant<PatrolBehavior, InteractableBehavior, EventListenerBehavior, ChaseBehavior, FollowPointBehaviour>;

    struct BehaviorComponent {
        BehaviorType type = BehaviorType::None;
        BehaviorData data;
    };
    struct  Health {
        float value = 1.0f;
        std::stack<Entity> healthpoints;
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
    } // namespace Ecs

    // Hash für MeshKey
    namespace std {
        template<>
        struct hash<Ecs::MeshKey> {
            size_t operator()(Ecs::MeshKey const &k) const noexcept {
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
