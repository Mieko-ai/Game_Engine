#include "ModelLibrary.h"

#include <algorithm>
#include <cmath>
#include <deque>
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#include <glm/gtc/matrix_transform.hpp>

#include "core/ThreadSafeQueue.h"
#include "GltfModelImporter.h"

namespace {

struct ModelUploadJob {
    ModelHandle handle = kInvalidModel;
    std::vector<MeshData> meshes;
};

struct ModelSlot {
    std::shared_ptr<ModelAsset> asset;
    bool ready = false;
    bool failed = false;
};

std::deque<ModelSlot> g_models;
std::unordered_map<std::string, ModelHandle> g_modelByPath;
std::mutex g_modelMutex;
ThreadSafeQueue<ModelUploadJob> g_modelUploads;

// Implementierung; ModelLibrary::rebuildGlobalMatrices ist die oeffentliche
// Fassade. Getrennte Namen, weil ein unqualifizierter Aufruf aus der
// Member-Funktion sonst auf sich selbst zeigen wuerde.
void rebuildGlobalMatricesImpl(const ModelAsset& model, ModelPoseScratch& scratch) {
    scratch.globalMatrices.assign(model.nodes.size(), glm::mat4(1.0f));
    scratch.nodeState.assign(model.nodes.size(), 0);
    const auto evaluateNode = [&](size_t index, auto&& self) -> const glm::mat4& {
        if (scratch.nodeState[index] == 2) return scratch.globalMatrices[index];
        if (scratch.nodeState[index] == 1)
            throw std::runtime_error("Model pose: Zyklus in der Node-Hierarchie");
        scratch.nodeState[index] = 1;
        const ModelNode& node = model.nodes[index];
        const glm::mat4 local = node.hasMatrixTransform
            ? node.localMatrix
            : glm::translate(glm::mat4(1.0f), scratch.translations[index]) *
              glm::mat4_cast(scratch.rotations[index]) *
              glm::scale(glm::mat4(1.0f), scratch.scales[index]);
        if (node.parent >= 0 && static_cast<size_t>(node.parent) < model.nodes.size())
            scratch.globalMatrices[index] = self(static_cast<size_t>(node.parent), self) * local;
        else
            scratch.globalMatrices[index] = local;
        scratch.nodeState[index] = 2;
        return scratch.globalMatrices[index];
    };
    for (size_t i = 0; i < model.nodes.size(); ++i)
        evaluateNode(i, evaluateNode);
}

} // namespace

ModelHandle ModelLibrary::requestModel(const std::string& path) {
    const std::string key = path;
    {
        std::lock_guard<std::mutex> lock(g_modelMutex);
        auto found = g_modelByPath.find(key);
        if (found != g_modelByPath.end()) return found->second;
    }

    // The importer only performs CPU/file work. It runs on the caller thread,
    // which is the existing asset-loader worker for model components.
    ModelCpuData cpuData = GltfModelImporter::load(path);
    auto asset = std::make_shared<ModelAsset>(std::move(cpuData.asset));

    std::lock_guard<std::mutex> lock(g_modelMutex);
    if (auto found = g_modelByPath.find(key); found != g_modelByPath.end())
        return found->second;

    const ModelHandle handle = static_cast<ModelHandle>(g_models.size());
    g_models.push_back(ModelSlot{std::move(asset), false, false});
    g_modelByPath.emplace(key, handle);
    g_modelUploads.push(ModelUploadJob{handle, std::move(cpuData.meshes)});
    return handle;
}

bool ModelLibrary::isModelReady(ModelHandle handle) {
    std::lock_guard<std::mutex> lock(g_modelMutex);
    return handle < g_models.size() && g_models[handle].ready;
}

std::shared_ptr<const ModelAsset> ModelLibrary::getReadyModel(ModelHandle handle) {
    std::lock_guard<std::mutex> lock(g_modelMutex);
    if (handle >= g_models.size() || !g_models[handle].ready) return {};
    return g_models[handle].asset;
}

void ModelLibrary::handleModelLoadRequests() {
    std::vector<ModelUploadJob> jobs;
    g_modelUploads.drain_into(jobs);

    for (ModelUploadJob& job : jobs) {
        std::vector<MeshID> uploaded;
        uploaded.reserve(job.meshes.size());
        try {
            for (const MeshData& mesh : job.meshes)
                uploaded.push_back(MeshLibrary::createInstancedMesh(mesh));
        } catch (const std::exception& error) {
            std::cerr << "[ModelLibrary] GPU-Upload fehlgeschlagen für Handle "
                      << job.handle << ": " << error.what() << '\n';
            std::lock_guard<std::mutex> lock(g_modelMutex);
            if (job.handle < g_models.size()) g_models[job.handle].failed = true;
            continue;
        }

        std::lock_guard<std::mutex> lock(g_modelMutex);
        if (job.handle >= g_models.size() || !g_models[job.handle].asset ||
            uploaded.size() != g_models[job.handle].asset->parts.size()) {
            if (job.handle < g_models.size()) g_models[job.handle].failed = true;
            continue;
        }
        for (size_t i = 0; i < uploaded.size(); ++i)
            g_models[job.handle].asset->parts[i].mesh = uploaded[i];
        g_models[job.handle].ready = true;
    }
}

namespace {

// Kern der Clip-Abtastung. Arbeitet auf drei Vektoren, damit samplePose
// (ModelLocalPose) und evaluateGlobalPose (ModelPoseScratch) dieselbe
// Implementierung benutzen koennen.
void samplePoseInto(const ModelAsset& model,
                    const std::string& clipName,
                    float timeSeconds,
                    bool loop,
                    std::vector<glm::vec3>& translations,
                    std::vector<glm::quat>& rotations,
                    std::vector<glm::vec3>& scales) {
    translations.resize(model.nodes.size());
    rotations.resize(model.nodes.size());
    scales.resize(model.nodes.size());
    for (size_t i = 0; i < model.nodes.size(); ++i) {
        translations[i] = model.nodes[i].translation;
        rotations[i] = model.nodes[i].rotation;
        scales[i] = model.nodes[i].scale;
    }

    const ModelAnimationClip* clip = ModelLibrary::findClip(model, clipName);
    if (!clip && !model.animations.empty()) {
        // Der Rueckfall auf animations.front() war bisher stumm. Bei diesem Rig
        // ist das "A_TPose" — ein Tippfehler im Clipnamen liess die Figur also
        // einfach in T-Pose stehen, ohne jeden Hinweis. Einmal pro Name melden.
        // Nur Update-Thread (so dokumentiert bei evaluateGlobalPose), daher
        // genuegt ein einfaches static ohne Lock.
        static std::unordered_set<std::string> warnedClips;
        if (warnedClips.insert(clipName).second) {
            std::cerr << "[ModelLibrary] Clip '" << clipName << "' fehlt in "
                      << model.path << " — benutze stattdessen '"
                      << model.animations.front().name << "'.\n";
        }
        clip = &model.animations.front();
    }

    float sampleTime = std::max(0.0f, timeSeconds);
    if (clip && clip->duration > 0.0f) {
        if (loop) {
            sampleTime = std::fmod(sampleTime, clip->duration);
        } else {
            sampleTime = std::min(sampleTime, clip->duration);
        }
    }

    if (!clip) return;

    for (const ModelAnimationChannel& channel : clip->channels) {
        if (channel.node >= model.nodes.size() || channel.times.empty() || channel.values.empty()) continue;
        const auto upper = std::upper_bound(channel.times.begin(), channel.times.end(), sampleTime);
        const size_t left = upper == channel.times.begin()
            ? 0
            : static_cast<size_t>((upper - channel.times.begin()) - 1);
        const size_t right = std::min(left + 1, channel.times.size() - 1);
        float alpha = 0.0f;
        if (!channel.step && right != left) {
            const float span = channel.times[right] - channel.times[left];
            if (span > 0.0f) alpha = glm::clamp((sampleTime - channel.times[left]) / span, 0.0f, 1.0f);
        }

        const glm::vec4 a = channel.values[left];
        const glm::vec4 b = channel.values[right];
        switch (channel.path) {
            case ModelAnimationPath::Translation:
                translations[channel.node] = glm::mix(glm::vec3(a), glm::vec3(b), alpha);
                break;
            case ModelAnimationPath::Scale:
                scales[channel.node] = glm::mix(glm::vec3(a), glm::vec3(b), alpha);
                break;
            case ModelAnimationPath::Rotation: {
                const glm::quat qa = glm::normalize(glm::quat(a.w, a.x, a.y, a.z));
                const glm::quat qb = glm::normalize(glm::quat(b.w, b.x, b.y, b.z));
                rotations[channel.node] = glm::normalize(glm::slerp(qa, qb, alpha));
                break;
            }
        }
    }
}

// Gewicht eines Gelenks in einer Maske. Leere Maske = ganzer Koerper.
inline float maskWeightAt(const std::vector<float>& nodeWeight, size_t index) {
    if (nodeWeight.empty()) return 1.0f;
    return index < nodeWeight.size() ? nodeWeight[index] : 0.0f;
}

// Haben alle drei Vektoren die erwartete Laenge?
inline bool poseFits(const ModelLocalPose& pose, size_t nodeCount) {
    return pose.translations.size() == nodeCount &&
           pose.rotations.size() == nodeCount &&
           pose.scales.size() == nodeCount;
}

} // namespace

const ModelAnimationClip* ModelLibrary::findClip(const ModelAsset& model,
                                                 const std::string& clipName) {
    if (clipName.empty()) return nullptr;
    for (const ModelAnimationClip& candidate : model.animations)
        if (candidate.name == clipName) return &candidate;
    return nullptr;
}

void ModelLibrary::samplePose(const ModelAsset& model,
                              const std::string& clipName,
                              float timeSeconds,
                              bool loop,
                              ModelLocalPose& out) {
    samplePoseInto(model, clipName, timeSeconds, loop,
                   out.translations, out.rotations, out.scales);
}

void ModelLibrary::bindPose(const ModelAsset& model, ModelLocalPose& out) {
    const size_t nodeCount = model.nodes.size();
    out.translations.resize(nodeCount);
    out.rotations.resize(nodeCount);
    out.scales.resize(nodeCount);
    for (size_t i = 0; i < nodeCount; ++i) {
        out.translations[i] = model.nodes[i].translation;
        out.rotations[i] = model.nodes[i].rotation;
        out.scales[i] = model.nodes[i].scale;
    }
}

void ModelLibrary::poseToScratch(const ModelLocalPose& pose, ModelPoseScratch& out) {
    out.translations = pose.translations;
    out.rotations = pose.rotations;
    out.scales = pose.scales;
}

void ModelLibrary::blendMasked(ModelLocalPose& base, const ModelLocalPose& overlay,
                               const std::vector<float>& nodeWeight, float layerWeight) {
    const size_t nodeCount = base.translations.size();
    if (layerWeight <= 0.0f || !poseFits(overlay, nodeCount)) return;
    layerWeight = glm::clamp(layerWeight, 0.0f, 1.0f);

    for (size_t i = 0; i < nodeCount; ++i) {
        const float w = layerWeight * maskWeightAt(nodeWeight, i);
        if (w <= 0.0f) continue;
        base.translations[i] = glm::mix(base.translations[i], overlay.translations[i], w);
        base.rotations[i] = glm::normalize(
            glm::slerp(base.rotations[i], overlay.rotations[i], w));
        base.scales[i] = glm::mix(base.scales[i], overlay.scales[i], w);
    }
}

void ModelLibrary::blendAdditive(ModelLocalPose& base, const ModelLocalPose& clip,
                                 const ModelLocalPose& reference,
                                 const std::vector<float>& nodeWeight, float weight) {
    const size_t nodeCount = base.translations.size();
    if (weight <= 0.0f || !poseFits(clip, nodeCount) || !poseFits(reference, nodeCount))
        return;

    for (size_t i = 0; i < nodeCount; ++i) {
        const float w = weight * maskWeightAt(nodeWeight, i);
        if (w <= 0.0f) continue;

        base.translations[i] += w * (clip.translations[i] - reference.translations[i]);

        // Rotationsdifferenz im LOKALEN Gelenkraum: inverse(ref) * clip. Rechts
        // an die Basis multipliziert bleibt die Basisbewegung erhalten und die
        // Differenz legt sich darueber.
        const glm::quat delta =
            glm::normalize(glm::inverse(reference.rotations[i]) * clip.rotations[i]);
        base.rotations[i] = glm::normalize(
            glm::slerp(base.rotations[i], base.rotations[i] * delta, w));

        // Skalierung multiplikativ; Division durch ~0 vermeiden.
        glm::vec3 ratio(1.0f);
        for (int c = 0; c < 3; ++c) {
            const float ref = reference.scales[i][c];
            if (std::fabs(ref) > 1e-5f) ratio[c] = clip.scales[i][c] / ref;
        }
        base.scales[i] *= glm::mix(glm::vec3(1.0f), ratio, w);
    }
}

std::vector<float> ModelLibrary::buildNodeMask(const ModelAsset& model,
                                               const std::vector<std::string>& roots,
                                               bool includeChildren,
                                               float falloffPerLevel) {
    std::vector<float> weights;
    std::vector<int> rootIndices;
    for (const std::string& name : roots) {
        const int index = findNode(model, name);
        if (index >= 0) rootIndices.push_back(index);
        else
            std::cerr << "[ModelLibrary] Masken-Gelenk '" << name << "' fehlt in "
                      << model.path << ".\n";
    }
    if (rootIndices.empty()) return weights; // leer = Maske unbrauchbar

    weights.assign(model.nodes.size(), 0.0f);
    for (const int root : rootIndices) weights[static_cast<size_t>(root)] = 1.0f;

    if (includeChildren) {
        // Die Node-Liste ist nicht garantiert nach Tiefe sortiert, daher pro
        // Gelenk die Elternkette hochlaufen und auf einen markierten Vorfahren
        // pruefen. O(n * Tiefe) und nur beim Auflösen der Maske.
        for (size_t i = 0; i < model.nodes.size(); ++i) {
            if (weights[i] > 0.0f) continue;
            for (int parent = model.nodes[i].parent; parent >= 0;
                 parent = model.nodes[static_cast<size_t>(parent)].parent) {
                bool isRoot = false;
                for (const int root : rootIndices) isRoot = isRoot || parent == root;
                if (isRoot) { weights[i] = 1.0f; break; }
            }
        }
    }

    // Weicher Auslauf nach OBEN (Richtung Becken): ohne das schneidet ein
    // Oberkoerper-Layer hart an der Taille ab und der Rumpf knickt sichtbar.
    if (falloffPerLevel > 0.0f) {
        for (const int root : rootIndices) {
            int level = 1;
            for (int parent = model.nodes[static_cast<size_t>(root)].parent; parent >= 0;
                 parent = model.nodes[static_cast<size_t>(parent)].parent, ++level) {
                const float w = 1.0f - falloffPerLevel * static_cast<float>(level);
                if (w <= 0.0f) break;
                float& slot = weights[static_cast<size_t>(parent)];
                slot = std::max(slot, w);
            }
        }
    }

    return weights;
}

void ModelLibrary::evaluateGlobalPose(const ModelAsset& model,
                                      const std::string& clipName,
                                      float timeSeconds,
                                      bool loop,
                                      ModelPoseScratch& scratch) {
    samplePoseInto(model, clipName, timeSeconds, loop,
                   scratch.translations, scratch.rotations, scratch.scales);
    ModelLibrary::rebuildGlobalMatrices(model, scratch);
}

int ModelLibrary::findNode(const ModelAsset& model, const std::string& nodeName) {
    if (nodeName.empty()) return -1;
    for (size_t i = 0; i < model.nodes.size(); ++i)
        if (model.nodes[i].name == nodeName) return static_cast<int>(i);
    return -1;
}

void ModelLibrary::rebuildGlobalMatrices(const ModelAsset& model, ModelPoseScratch& scratch) {
    rebuildGlobalMatricesImpl(model, scratch);
}

void ModelLibrary::blendLocalPose(const ModelAsset& model,
                                  const ModelLocalPose& from,
                                  float alpha,
                                  ModelPoseScratch& target) {
    const size_t nodeCount = model.nodes.size();
    if (from.translations.size() == nodeCount &&
        from.rotations.size() == nodeCount &&
        from.scales.size() == nodeCount &&
        target.translations.size() == nodeCount &&
        target.rotations.size() == nodeCount &&
        target.scales.size() == nodeCount) {
        alpha = glm::clamp(alpha, 0.0f, 1.0f);
        for (size_t i = 0; i < nodeCount; ++i) {
            target.translations[i] = glm::mix(from.translations[i], target.translations[i], alpha);
            target.rotations[i] = glm::normalize(
                glm::slerp(from.rotations[i], target.rotations[i], alpha));
            target.scales[i] = glm::mix(from.scales[i], target.scales[i], alpha);
        }
    }
    ModelLibrary::rebuildGlobalMatrices(model, target);
}
