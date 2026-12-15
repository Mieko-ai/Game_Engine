#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include "MeshLibrary.h"
#include "resources/TexturLibary/TextureManager.h"

using ModelHandle = uint32_t;
constexpr ModelHandle kInvalidModel = static_cast<ModelHandle>(-1);

enum class ModelAnimationPath : uint8_t { Translation, Rotation, Scale };

struct ModelNode {
    // Gelenkname aus dem glTF ("spine_01", "foot_l", ...). Masken, IK und
    // Look-At adressieren Gelenke ueber den Namen, nicht ueber den Index —
    // Indizes verschieben sich beim naechsten Export.
    std::string name;
    int parent = -1;
    glm::vec3 translation{0.0f};
    glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
    glm::vec3 scale{1.0f};
    // Preserve authored glTF matrices exactly. Decomposing to TRS loses shear,
    // which can visibly corrupt joint hierarchies in some exported rigs.
    glm::mat4 localMatrix{1.0f};
    bool hasMatrixTransform = false;
};

struct ModelSkin {
    std::vector<uint32_t> jointNodes;
    std::vector<glm::mat4> inverseBindMatrices;
};

struct ModelAnimationChannel {
    uint32_t node = 0;
    ModelAnimationPath path = ModelAnimationPath::Translation;
    bool step = false;
    std::vector<float> times;
    std::vector<glm::vec4> values;
};

struct ModelAnimationClip {
    std::string name;
    float duration = 0.0f;
    std::vector<ModelAnimationChannel> channels;
};

enum class ModelAlphaMode : uint8_t { Opaque, Mask, Blend };

struct ModelPart {
    MeshID mesh = kInvalidMesh;
    TextureHandle texture = -1;
    glm::vec4 baseColor{1.0f};
    int node = -1;
    int skin = -1;
    ModelAlphaMode alphaMode = ModelAlphaMode::Opaque;
    float alphaCutoff = 0.5f;
    bool doubleSided = false;
    bool outline = false;
};

struct ModelAsset {
    std::string path;
    std::vector<ModelPart> parts;
    std::vector<ModelNode> nodes;
    std::vector<ModelSkin> skins;
    std::vector<ModelAnimationClip> animations;
};

struct ModelCpuData {
    ModelAsset asset;
    std::vector<MeshData> meshes; // positionally matched with asset.parts
};

struct ModelPoseScratch {
    std::vector<glm::vec3> translations;
    std::vector<glm::quat> rotations;
    std::vector<glm::vec3> scales;
    std::vector<glm::mat4> globalMatrices;
    std::vector<uint8_t> nodeState;
};

// Local TRS pose retained between render snapshots to support interruptible
// animation cross-fades without keeping a second full matrix palette per entity.
struct ModelLocalPose {
    std::vector<glm::vec3> translations;
    std::vector<glm::quat> rotations;
    std::vector<glm::vec3> scales;
};

class ModelLibrary {
public:
    // CPU .gltf parsing runs on the caller (normally a loader worker).
    // GPU objects are created later by handleModelLoadRequests on the GL thread.
    static ModelHandle requestModel(const std::string& path);
    static bool isModelReady(ModelHandle handle);
    static std::shared_ptr<const ModelAsset> getReadyModel(ModelHandle handle);

    static void handleModelLoadRequests();

    // Evaluates an animation pose from immutable model data. Called only from
    // the update thread while constructing that frame's render snapshot.
    static void evaluateGlobalPose(const ModelAsset& model,
                                   const std::string& clipName,
                                   float timeSeconds,
                                   bool loop,
                                   ModelPoseScratch& scratch);

    // Blends a retained local pose into an evaluated target pose and rebuilds
    // the global hierarchy. Rotation uses quaternion slerp.
    static void blendLocalPose(const ModelAsset& model,
                               const ModelLocalPose& from,
                               float alpha,
                               ModelPoseScratch& target);

    // Gelenkindex zu einem Node-Namen, oder -1. Lineare Suche; nur beim
    // Auflösen von Masken/IK-Bezügen aufrufen, nicht pro Frame.
    static int findNode(const ModelAsset& model, const std::string& nodeName);

    static const ModelAnimationClip* findClip(const ModelAsset& model,
                                              const std::string& clipName);

    // Reine Abtastung eines Clips in die lokale TRS-Pose, ohne die globale
    // Hierarchie zu bauen. evaluateGlobalPose = samplePose + rebuildGlobalMatrices.
    // Unbekannter Clipname verhaelt sich wie bei evaluateGlobalPose (erster Clip
    // als Rueckfall, mit Warnung) — fuer Layer vorher findClip pruefen.
    static void samplePose(const ModelAsset& model,
                           const std::string& clipName,
                           float timeSeconds,
                           bool loop,
                           ModelLocalPose& out);

    // Unanimierte Ruhelage des Rigs (Node-TRS aus dem glTF). Referenzpose fuer
    // additive Layer, wenn kein Referenzclip angegeben ist.
    static void bindPose(const ModelAsset& model, ModelLocalPose& out);

    // Overlay ueber die Basis legen. nodeWeight darf leer sein (ganzer Koerper),
    // sonst gilt pro Gelenk nodeWeight[i] * layerWeight.
    static void blendMasked(ModelLocalPose& base, const ModelLocalPose& overlay,
                            const std::vector<float>& nodeWeight, float layerWeight);

    // Additiv: base + gewicht * (clip - reference), pro Gelenk im LOKALEN Raum.
    // So ueberlagert sich eine Bewegung (Atmen, Neigen) der Basisanimation,
    // statt sie zu ersetzen.
    static void blendAdditive(ModelLocalPose& base, const ModelLocalPose& clip,
                              const ModelLocalPose& reference,
                              const std::vector<float>& nodeWeight, float weight);

    // Gewichtsmaske aus Gelenknamen: die Wurzeln (und optional alle ihre
    // Kinder) bekommen 1,0; daruberliegende Gelenke fallen mit falloffPerLevel
    // je Hierarchieebene ab, damit ein Oberkoerper-Layer nicht hart an der
    // Taille abschneidet. Leeres Ergebnis = keine Wurzel gefunden.
    static std::vector<float> buildNodeMask(const ModelAsset& model,
                                            const std::vector<std::string>& roots,
                                            bool includeChildren,
                                            float falloffPerLevel);

    // Lokale Pose in den Scratch uebernehmen; die globalen Matrizen baut
    // danach rebuildGlobalMatrices.
    static void poseToScratch(const ModelLocalPose& pose, ModelPoseScratch& out);

    // Baut die globalen Matrizen aus den lokalen TRS-Werten in scratch neu auf.
    // Nach jedem Eingriff in die Pose (IK, Look-At) noetig.
    static void rebuildGlobalMatrices(const ModelAsset& model, ModelPoseScratch& scratch);
};
