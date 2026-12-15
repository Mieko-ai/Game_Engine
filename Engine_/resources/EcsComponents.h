#pragma once
#include <cstdint>
#include <functional>
#include <stack>
#include <string>
#include <unordered_map>
#include <variant>
#include <vector>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include "ecs/EntityId.h"
#include "glm/fwd.hpp"

#include "MeshLibary/MeshLibrary.h"
#include "MeshLibary/ModelLibrary.h"
#include "ShaderLibary/ShaderLibary.h"
#include "glm/detail/type_quat.hpp"
#include "TexturLibary/TextureManager.h"

enum class ColliderType {
    Solid, // Wand/Objekt blockiert (Legacy-Ecs-Pfad; der flecs-Pfad nutzt coll::Solid)
    Trigger, // löst Events aus
    Hitbox, // kann Schaden empfangen
    Attackbox, // verursacht Schaden
    None
};
struct Collision {
    glm::vec3 penetration;
    glm::vec3 normal;
};


enum CollisionLayers : uint8_t {
    LAYER_PLAYER = 1 << 0, // 0001
    LAYER_ENTITY = 1 << 1, // 0010
    LAYER_WALL = 1 << 2, // 0100
    LAYER_PROJECTILE = 1 << 3, // 1000
};


struct Collider {
    glm::vec3 size{1};
    glm::vec3 offset{0};
    CollisionLayers layer;
    CollisionLayers mask;
};

struct InChunk {};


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

    struct ShaderId {
        ShaderType value;
    };

    struct TextureComponent {
        int baseLayer; // Layer-Offset im Array
        int layerFromBase;
        int frameCountTotal; // wie viele Frames im ganzen Sheet
        TextureHandle handle;
    };

    struct MultiTextureComponent {
        TextureHandle handles[32]   = {};
        int           baseLayers[32] = {};
        int           count          = 0;
    };

    struct ModelComponent {
        ModelHandle handle = kInvalidModel;
    };

    // Laufzeitsteuerung einer importierten Skelettanimation. Die Gelenkpose
    // wird pro Update-Frame berechnet und als Matrixpalette im RenderSnapshot
    // veröffentlicht, nicht als ECS-Zeiger an den Renderthread gereicht.
    struct SkeletalAnimationComponent {
        std::string clip;
        float timeSeconds = 0.0f;
        float playbackSpeed = 1.0f;
        bool loop = true;
        // Dauer des Cross-Fades IN diesen Clip. Setzt das Zustandssystem beim
        // Wechsel aus der Clip-Bibliothek; vorher war das global hart 0,18 s.
        float fadeSeconds = 0.18f;
        // Name des Zustands aus SkeletalClipLibrary (z.B. "jog"), nicht des
        // glTF-Clips. Leer, solange kein Zustandssystem die Entity steuert.
        std::string state;
    };

    // Ein benannter Zustand des Animationsblatts. Die Clips selbst liegen im
    // glTF; dieses Blatt waehlt sie aus und beschreibt die Wiedergabe.
    struct SkeletalClipDef {
        std::string clip;          // Animationsname im glTF, z.B. "Walk_Loop"
        float speed = 1.0f;
        bool  loop = true;
        float fadeSeconds = 0.18f; // Uebergangsdauer in DIESEN Zustand
        // Vorwaertsgeschwindigkeit in m/s, fuer die der Clip gebaut wurde.
        // > 0 schaltet die Tempoanpassung ein (playbackSpeed = v / groundSpeed),
        // damit die Fuesse nicht ueber den Boden rutschen. 0 = festes Tempo.
        float groundSpeed = 0.0f;
        // Schrittphase vom vorigen Zustand uebernehmen. Ohne das zuckt der
        // Schritt beim Uebergang Walk -> Jog -> Sprint.
        bool  syncPhase = false;
        // Wofuer dieser Zustand zustaendig ist. Das Zustandssystem waehlt nach
        // Rolle, nicht nach Namen — so bleibt die Tabelle erweiterbar, ohne
        // Code anzufassen. Bekannt: "idle", "ground", "crouch_idle",
        // "crouch_ground", "jump_start", "jump_loop", "jump_land".
        // Leer = das System waehlt diesen Zustand nie selbst (nur manuell).
        std::string role;
    };

    // Alle Zustaende eines Entitys, aus dem Animationsblatt geladen. Ersetzt
    // die hartkodierten Clipnamen im Spielcode.
    struct SkeletalClipLibrary {
        std::unordered_map<std::string, SkeletalClipDef> clips;
        std::string defaultState;

        const SkeletalClipDef* find(const std::string& state) const {
            const auto it = clips.find(state);
            return it == clips.end() ? nullptr : &it->second;
        }
    };

    // Was der Spielcode (oder eine KI) der Animation mitteilt. Alles andere
    // leitet das Zustandssystem aus Rigidbody und Zeit selbst ab.
    struct LocomotionIntent {
        bool crouch = false;
        bool jumpRequested = false;
    };

    enum class AnimationBlendMode : uint8_t {
        Override, // ersetzt die Basispose in der Maske
        Additive  // legt die Differenz zur Referenzpose obendrauf
    };

    // Gewichtsmaske ueber die Gelenke, im Asset ueber GELENKNAMEN beschrieben.
    // Die Auflösung in Indizes passiert erst, wenn das Modell geladen ist —
    // der Lade-Worker kennt das Rig noch nicht.
    struct AnimationMask {
        std::string name;
        std::vector<std::string> roots;   // z.B. {"spine_01"} oder {"thigh_l","thigh_r"}
        bool  includeChildren = true;
        // Gewichtsabfall je Hierarchieebene OBERHALB der Wurzel. 0 = harte
        // Kante; ~0,25 laesst einen Oberkoerper-Layer weich auslaufen, statt
        // den Rumpf an der Taille zu knicken.
        float falloff = 0.0f;
        std::vector<float> nodeWeight;    // aufgeloest; leer = unbrauchbar
        bool  resolved = false;
    };

    // Ein Animations-Layer ueber der Basis-Locomotion. Damit laufen Beine und
    // Oberkoerper getrennt: Laufzyklus unten, Geraet bedienen oder Waffe
    // halten oben.
    struct AnimationLayer {
        std::string name;
        std::string clip;       // glTF-Clipname; leer = Layer tut nichts
        std::string reference;  // Referenzclip fuer additiv; leer = Bindpose
        std::string mask;       // Name einer AnimationMask; leer = ganzer Koerper
        // Wer das Zielgewicht bestimmt. Leer = niemand (Spiellogik/Debug-UI).
        // "idle" = das Zustandssystem blendet den Layer im Stand ein und beim
        // Losgehen aus (dezente Atem-/Scanbewegung).
        std::string driver;
        int   maskIndex = -2;   // -2 = unaufgeloest, -1 = ganzer Koerper
        AnimationBlendMode mode = AnimationBlendMode::Override;
        float weight = 0.0f;           // aktuelles, gefahrenes Gewicht
        float targetWeight = 0.0f;     // Ziel; Treiber oder Spiellogik setzt es
        float configuredWeight = 0.0f; // Gewicht aus dem Blatt = Obergrenze
        float fadeSeconds = 0.15f;     // Zeit fuer den Weg zum Zielgewicht
        float timeSeconds = 0.0f;
        float speed = 1.0f;
        bool  loop = true;
    };

    struct AnimationLayers {
        std::vector<AnimationMask>  masks;
        std::vector<AnimationLayer> layers;

        AnimationLayer* find(const std::string& layerName) {
            for (AnimationLayer& layer : layers)
                if (layer.name == layerName) return &layer;
            return nullptr;
        }
    };

    // Fuss-IK: setzt die Fuesse auf unebenes Terrain und gleicht die Huefte
    // aus, damit das andere Bein nicht ueberstreckt. Zwei-Bone-IK pro Bein.
    //
    // Die Gelenknamen kommen aus dem Animationsblatt; die *Node-Indizes*
    // werden erst aufgeloest, wenn das Modell geladen ist (der Lade-Worker
    // kennt das Rig noch nicht).
    struct FootIk {
        bool enabled = true;
        std::string hip = "pelvis";
        std::string thigh[2]{"thigh_l", "thigh_r"};
        std::string calf[2]{"calf_l", "calf_r"};
        std::string foot[2]{"foot_l", "foot_r"};

        float probeUp = 0.6f;    // Start des Suchstrahls ueber dem Fuss (m)
        float maxDrop = 0.8f;    // wie weit ein Fuss nach UNTEN folgen darf (m)
        float maxRise = 0.5f;    // wie weit nach OBEN (Stufe, Halbblock) (m)
        float footOffset = 0.0f; // Feinkorrektur der Sohlenhoehe (m)
        // Das Rig besteht aus STARREN Teilen (kein Vertex-Skinning). Bei zu
        // starker Kniebeuge klaffen zwischen Ober- und Unterschenkel Luecken,
        // die die Player_Knee_*-Kugeln nicht mehr verdecken.
        float maxKneeBendDeg = 110.0f;
        float maxFootRollDeg = 25.0f; // Fussneigung an die Flaechennormale
        float blendSeconds = 0.12f;   // Reaktionszeit der Glaettung
        float weight = 1.0f;          // Gesamtstaerke; 0 = aus

        // ── Laufzeit ───────────────────────────────────────────────────────
        int   hipNode = -2;           // -2 = noch nicht aufgeloest
        int   thighNode[2]{-2, -2};
        int   calfNode[2]{-2, -2};
        int   footNode[2]{-2, -2};
        bool  resolveFailed = false;  // Rig passt nicht; IK bleibt aus
        float legTargetY[2]{0.0f, 0.0f};
        bool  legPrimed[2]{false, false};
        glm::vec3 legNormal[2]{glm::vec3(0.0f, 1.0f, 0.0f),
                               glm::vec3(0.0f, 1.0f, 0.0f)};
        float hipOffset = 0.0f;       // geglaetteter Hueftversatz (Welt-Y)
        float activeWeight = 0.0f;    // eingeblendet; 0 in der Luft
    };

    // Kopf schaut zu etwas Interessantem und kehrt sonst in die Ruhelage
    // zurueck. Greift NACH der Animation in die Pose ein, ueberlagert also
    // jeden Clip.
    struct HeadLookAt {
        bool enabled = true;
        std::string head = "Head";
        std::string neck = "neck_01";
        // Wie sich die Drehung auf Hals und Kopf verteilt. Wird intern auf
        // Summe 1 normiert; ein Teil im Hals laesst die Drehung natuerlicher
        // aussehen als ein allein verdrehter Kopf.
        float neckShare = 0.35f;
        float maxYawDeg = 70.0f;
        float maxPitchDeg = 35.0f;
        float smoothSeconds = 0.25f;
        float radius = 14.0f; // Suchradius fuer Ziele (m)
        float weight = 1.0f;

        int   headNode = -2;  // -2 = unaufgeloest
        int   neckNode = -2;
        bool  resolveFailed = false;
        // Blickachse des Kopfes in SEINEM eigenen Gelenkraum, aus der Bindpose
        // abgeleitet (das Modell schaut im Modellraum nach +Z).
        glm::vec3 localForward{0.0f, 0.0f, 1.0f};
        glm::vec3 aimModel{0.0f, 0.0f, 1.0f}; // geglaettete Zielrichtung
        bool  primed = false;
        float activeWeight = 0.0f;
    };

    // Oberkoerper neigt sich beim Rennen in die Kurve.
    struct TorsoLean {
        bool enabled = true;
        std::string spine[3]{"spine_01", "spine_02", "spine_03"};
        float maxLeanDeg = 12.0f;
        // Grad Neigung pro (rad/s Gierrate * m/s Geschwindigkeit). Negativ
        // dreht die Neigungsrichtung um, falls sie am Rig verkehrt wirkt.
        float degPerYawRate = 1.6f;
        float smoothSeconds = 0.18f;
        float weight = 1.0f;

        int   spineNode[3]{-2, -2, -2};
        bool  resolveFailed = false;
        // Neigungsachse je Wirbel in dessen Gelenkraum (aus der Bindpose).
        glm::vec3 localAxis[3]{glm::vec3(0.0f, 0.0f, 1.0f),
                               glm::vec3(0.0f, 0.0f, 1.0f),
                               glm::vec3(0.0f, 0.0f, 1.0f)};
        float lean = 0.0f;  // geglaetteter Winkel in Grad
        glm::quat lastRotation{1.0f, 0.0f, 0.0f, 0.0f};
        bool  primed = false;
    };

    // Die fertig ausgewertete Gelenkpose einer Entity: Ergebnis der
    // Animationskette, Eingang fuer die Matrixpalette im RenderSnapshot.
    //
    // Liegt bewusst als Component vor und wird vom "model"-Binding gleich
    // mitangelegt. Wuerde sie erst zur Laufzeit per set() entstehen, schoebe
    // flecs die Entity dabei in eine andere Tabelle und entwertete die
    // Component-Referenzen der laufenden Iteration.
    struct SkeletalPose {
        ModelPoseScratch pose;    // lokale TRS + globale Matrizen
        ModelLocalPose   current; // zuletzt gezeigte lokale Pose (fuer Cross-Fade)
        ModelLocalPose   from;    // Startpose des laufenden Uebergangs
        ModelHandle      model = kInvalidModel;
        std::string      clip;         // Clip, auf den der Blend-Zustand passt
        float            fadeElapsed = 0.0f;
        bool             transitioning = false;
        // Erst wenn das hier true ist, enthaelt pose.globalMatrices einen in
        // diesem Frame gueltigen Stand.
        bool             valid = false;
    };



    // Rigidbody ist strikt „wertartig“ (keine Zeiger), damit SparseSet swap-pop-freundlich bleibt.
    struct Rigidbody {
        float mass = 1.0f; // <=0 => statisch
        float invMass = 0.0f; // abgeleitet; bei statisch 0
        float linearDamping = 0.02f; // 0..1 (klein = wenig Dämpfung pro Schritt)
        bool useGravity = true;
        glm::vec3 velocity{0.0f};
        glm::vec3 forceAccum{0.0f}; // pro Schritt gesammelte Kräfte

        glm::vec3 movement{0.0f};
        bool isGrounded = false;
        bool wasGrounded = false;

        // Temporärer vertikaler Lift für geglättetes Voxel-Step-up.
        bool stepActive = false;
        float stepTargetHeight = 0.0f;
        float stepElapsed = 0.0f;
        float stepDuration = 0.18f;
        float ledgeGraceRemaining = 0.0f;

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
        bool isOneShot = false; // einmalig abspielen, dann zurück zu defaultClipName
        bool isInterruptible = false; // setLoop() kann diesen One-Shot sofort unterbrechen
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
        std::string previousClipName;    // für Audio-Trigger: letzter abgespielter Clip
    };

    // Mappt Animations-Clip-Namen auf SoundIDs — wird in WorldBase für Auto-Audio-Trigger genutzt
    struct AnimationSoundMap {
        std::unordered_map<std::string, uint32_t> clipSounds; // clip name -> SoundID
        uint32_t currentlyPlayingSound = UINT32_MAX; // INVALID_SOUND_ID: zum Stoppen beim Clip-Wechsel
    };


    // ─────────────────────────────────────────────────────────────────────────
    //  Behavior-Komponenten
    // ─────────────────────────────────────────────────────────────────────────

    struct  Health {
        float value = 1.0f;
        std::stack<Entity> healthpoints;
    };

    struct AnimationCallback {
        std::string clipName;
        std::function<void(Entity)> onFinished;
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
