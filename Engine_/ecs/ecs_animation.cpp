//
// Animations-Kette auf dem Update-Thread. Siehe ecs_animation.h fuer die
// Einordnung in die Systemreihenfolge.
//

#include "ecs_animation.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <unordered_set>

#include <glm/glm.hpp>

#include <resources/EcsComponents.h>

#include "resources/MeshLibary/ModelLibrary.h"
#include "resources/MeshLibary/TwoBoneIK.h"
#include "world/ChunkManager.h"

namespace {

// Darunter gilt die Entity als stehend (m/s).
constexpr float kMoveEpsilon = 0.15f;
// Fallstrecke, ab der eine Landung die Landeanimation wert ist (Meter). Ohne
// diese Schwelle spielt schon jede Treppenstufe die Landung.
constexpr float kFallAnimationThreshold = 1.25f;
// Tempoanpassung begrenzen: darunter wirkt der Clip wie Zeitlupe, darueber wie
// Trippeln. Ausserhalb des Bands waehlt die Rollenzuordnung einen anderen Clip.
constexpr float kMinPlaybackSpeed = 0.55f;
constexpr float kMaxPlaybackSpeed = 1.75f;
// Der laufende Zustand muss um diesen log-Abstand schlechter passen, bevor
// umgeschaltet wird — sonst flattert die Wahl genau an der Grenze zwischen
// zwei Clips, etwa beim Beschleunigen von Gehen auf Joggen.
constexpr float kRoleSwitchHysteresis = 0.15f;

// Rollennamen, die das Zustandssystem selbst waehlt. Alles andere in der
// Clip-Bibliothek ist nur manuell erreichbar (Debug-UI, Spiellogik).
constexpr const char* kRoleIdle         = "idle";
constexpr const char* kRoleGround       = "ground";
constexpr const char* kRoleCrouchIdle   = "crouch_idle";
constexpr const char* kRoleCrouchGround = "crouch_ground";
constexpr const char* kRoleJumpStart    = "jump_start";
constexpr const char* kRoleJumpLoop     = "jump_loop";
constexpr const char* kRoleJumpLand     = "jump_land";

// Leere Maske heisst "ganzer Koerper" (siehe ModelLibrary::blendMasked).
const std::vector<float> kWholeBody;

// ── Modellraum <-> Weltraum ────────────────────────────────────────────────
// Der Entity-Vertexshader rechnet: world = R(quat) * (scale * modelPos) + pos.
// Diese beiden Helfer bilden das exakt nach, damit die IK dort hinzielt, wo
// das Modell wirklich gezeichnet wird.
glm::vec3 modelToWorld(const ecs::Transformation& t, const glm::vec3& modelPos) {
    return glm::mat3_cast(glm::normalize(t.rotation)) * (modelPos * t.scale) + t.position;
}

// Nur Richtung (ohne Translation), inklusive der inversen Skalierung.
glm::vec3 worldDirToModel(const ecs::Transformation& t, const glm::vec3& worldDir) {
    const glm::vec3 unrotated =
        glm::transpose(glm::mat3_cast(glm::normalize(t.rotation))) * worldDir;
    return glm::vec3(
        std::fabs(t.scale.x) > 1e-6f ? unrotated.x / t.scale.x : 0.0f,
        std::fabs(t.scale.y) > 1e-6f ? unrotated.y / t.scale.y : 0.0f,
        std::fabs(t.scale.z) > 1e-6f ? unrotated.z / t.scale.z : 0.0f);
}

// Rahmen-unabhaengige exponentielle Annaeherung.
float approach(float current, float target, float timeConstant, float deltaTime) {
    if (timeConstant <= 0.0f) return target;
    const float alpha = 1.0f - std::exp(-std::max(0.0f, deltaTime) / timeConstant);
    return current + (target - current) * alpha;
}

float clipDurationOf(const ModelAsset* model, const std::string& clipName) {
    if (!model || clipName.empty()) return 0.0f;
    for (const ModelAnimationClip& clip : model->animations)
        if (clip.name == clipName) return clip.duration;
    return 0.0f;
}

// Wie gut passt `speed` zu diesem Clip? Bewertet im VERHAELTNIS, nicht in der
// Differenz: ein Clip passt, wenn der noetige playbackSpeed nahe 1 liegt.
// Dadurch wechselt die Wahl beim geometrischen Mittel zweier Clips — genau
// dort, wo beide gleich stark verzerrt waeren.
float roleScore(const ecs::SkeletalClipDef& def, float speed) {
    if (def.groundSpeed <= 0.0f) return 0.0f; // gilt fuer jede Geschwindigkeit
    return std::fabs(std::log(std::max(speed, 1e-3f) / def.groundSpeed));
}

// Bester Zustand einer Rolle; der laufende bekommt einen Bonus (Hysterese).
const std::string* pickState(const ecs::SkeletalClipLibrary& library,
                             const char* role, float speed,
                             const std::string& current) {
    const std::string* best = nullptr;
    float bestScore = 0.0f;
    for (const auto& entry : library.clips) {
        if (entry.second.role != role) continue;
        const float score = roleScore(entry.second, speed) -
                            (entry.first == current ? kRoleSwitchHysteresis : 0.0f);
        if (!best || score < bestScore) {
            best = &entry.first;
            bestScore = score;
        }
    }
    return best;
}

// Setzt einen Zustand. Clipname und Zeit wechseln nur, wenn der Clip sich
// wirklich aendert: zwei Zustaende duerfen denselben glTF-Clip benutzen, ohne
// dass die Wiedergabe neu anlaeuft.
// Rueckgabe: Laufzeit des Clips in Sekunden bei diesem Tempo (fuer One-Shots).
float applyState(ecs::SkeletalAnimationComponent& animation,
                 const ecs::SkeletalClipLibrary& library,
                 const ModelAsset* model,
                 const std::string& stateName,
                 float speed) {
    const ecs::SkeletalClipDef* def = library.find(stateName);
    if (!def || def->clip.empty()) return 0.0f;

    float playback = def->speed;
    if (def->groundSpeed > 0.0f) {
        // Tempo an die tatsaechliche Geschwindigkeit koppeln, damit die Fuesse
        // nicht ueber den Boden rutschen.
        playback = def->speed * glm::clamp(speed / def->groundSpeed,
                                           kMinPlaybackSpeed, kMaxPlaybackSpeed);
    }

    if (animation.clip != def->clip) {
        float newTime = 0.0f;
        const ecs::SkeletalClipDef* oldDef = library.find(animation.state);
        const float oldDuration = clipDurationOf(model, animation.clip);
        const float newDuration = clipDurationOf(model, def->clip);
        if (def->syncPhase && oldDef && oldDef->syncPhase &&
            oldDuration > 1e-4f && newDuration > 1e-4f) {
            // Schrittphase uebernehmen. Ohne das springt der Fuss beim Wechsel
            // Gehen auf Joggen aus der Mitte des Schritts zurueck an den
            // Anfang, und der Cross-Fade blendet in ein sichtbares Zucken.
            const float phase = std::fmod(animation.timeSeconds, oldDuration) / oldDuration;
            newTime = phase * newDuration;
        }
        animation.clip = def->clip;
        animation.timeSeconds = newTime;
    }

    animation.state = stateName;
    animation.playbackSpeed = playback;
    animation.loop = def->loop;
    animation.fadeSeconds = def->fadeSeconds;

    const float duration = clipDurationOf(model, def->clip);
    return playback > 1e-4f ? duration / playback : duration;
}

} // namespace

void ecs_animation::updateLocomotionStates(float deltaTime) {
    if (!world_) return;

    ++frameCounter_;

    world_->query<ecs::SkeletalAnimationComponent, ecs::SkeletalClipLibrary,
                  ecs::Rigidbody, ecs::Transformation, ecs::ModelComponent>()
        .run([this, deltaTime](flecs::iter& it) {
            while (it.next()) {
                auto animations = it.field<ecs::SkeletalAnimationComponent>(0);
                auto libraries  = it.field<ecs::SkeletalClipLibrary>(1);
                auto bodies     = it.field<ecs::Rigidbody>(2);
                auto transforms = it.field<ecs::Transformation>(3);
                auto models     = it.field<ecs::ModelComponent>(4);

                for (auto i : it) {
                    const flecs::entity entity = it.entity(i);
                    ecs::SkeletalAnimationComponent& animation = animations[i];
                    const ecs::SkeletalClipLibrary& library = libraries[i];
                    const ecs::Rigidbody& body = bodies[i];

                    std::shared_ptr<const ModelAsset> model =
                        ModelLibrary::getReadyModel(models[i].handle);
                    if (!model) continue;

                    LocomotionRuntime& runtime = locomotion_[entity.id()];
                    runtime.lastFrame = frameCounter_;

                    bool crouch = false;
                    bool jumpRequested = false;
                    if (entity.has<ecs::LocomotionIntent>()) {
                        const ecs::LocomotionIntent& intent =
                            entity.get<ecs::LocomotionIntent>();
                        crouch = intent.crouch;
                        jumpRequested = intent.jumpRequested;
                    }

                    // Bewegung aus dem KOLLISIONSAUFGELOESTEN Delta, nicht aus
                    // velocity: laeuft die Figur in eine Wand, sollen die Beine
                    // stehen bleiben statt auf der Stelle zu rennen.
                    const float horizontalSpeed =
                        glm::length(glm::vec2(body.movement.x, body.movement.z)) /
                        std::max(deltaTime, 1e-4f);
                    const bool moving = horizontalSpeed > kMoveEpsilon;

                    // Flugverfolgung. Reihenfolge wie bisher in Player::update:
                    // erst Landung und Boden auswerten, dann den neuen Sprung —
                    // sonst loescht eine Landung im selben Tick (Bunny-Hop) das
                    // Flag des gerade gestarteten Sprungs wieder.
                    const bool justLanded = body.isGrounded && !body.wasGrounded;
                    const float fallDistance =
                        std::max(0.0f, runtime.airborneStartY - transforms[i].position.y);
                    const bool significantFall = fallDistance > kFallAnimationThreshold;

                    if (body.isGrounded) {
                        // isGrounded kann nach dem Absprung einen Tick true
                        // bleiben, waehrend die Entity noch steigt.
                        if (justLanded || body.velocity.y <= 0.0f)
                            runtime.airborneFromJump = false;
                        runtime.airborneStartY = transforms[i].position.y;
                    } else {
                        runtime.airborneStartY =
                            std::max(runtime.airborneStartY, transforms[i].position.y);
                    }
                    if (jumpRequested) runtime.airborneFromJump = true;

                    if (runtime.oneShotRemaining > 0.0f)
                        runtime.oneShotRemaining -= std::max(0.0f, deltaTime);

                    // Priorisierte Auswahl. Absprung und Landung duerfen einen
                    // laufenden One-Shot abbrechen, alles andere nicht — so
                    // wird Jump_Start nicht uebersprungen, wenn isGrounded
                    // einen Tick nachhinkt.
                    const std::string* target = nullptr;
                    bool startsOneShot = false;

                    if (jumpRequested) {
                        target = pickState(library, kRoleJumpStart, 0.0f, animation.state);
                        startsOneShot = target != nullptr;
                    }
                    if (!target && justLanded &&
                        (runtime.airborneFromJump || significantFall)) {
                        target = pickState(library, kRoleJumpLand, 0.0f, animation.state);
                        startsOneShot = target != nullptr;
                    }
                    if (!target && runtime.oneShotRemaining > 0.0f &&
                        library.find(runtime.oneShotState)) {
                        target = &runtime.oneShotState;
                    }
                    if (!target && !body.isGrounded &&
                        (runtime.airborneFromJump || significantFall)) {
                        target = pickState(library, kRoleJumpLoop, 0.0f, animation.state);
                    }
                    if (!target && crouch) {
                        target = moving
                            ? pickState(library, kRoleCrouchGround, horizontalSpeed,
                                        animation.state)
                            : pickState(library, kRoleCrouchIdle, 0.0f, animation.state);
                    }
                    if (!target) {
                        target = moving
                            ? pickState(library, kRoleGround, horizontalSpeed,
                                        animation.state)
                            : pickState(library, kRoleIdle, 0.0f, animation.state);
                    }
                    // Kein passender Zustand im Blatt: lieber den Startzustand
                    // halten als stumm in die T-Pose zu fallen.
                    if (!target && !library.defaultState.empty())
                        target = &library.defaultState;
                    if (!target) continue;

                    const std::string stateName = *target;
                    const float runSeconds =
                        applyState(animation, library, model.get(), stateName,
                                   horizontalSpeed);
                    if (startsOneShot) {
                        runtime.oneShotState = stateName;
                        runtime.oneShotRemaining = runSeconds;
                    }
                }
            }
        });

    // Zustaende von Entities aufraeumen, die in diesem Tick nicht dabei waren
    // (zerstoert oder vom Chunk-Streaming entladen).
    for (auto it = locomotion_.begin(); it != locomotion_.end();) {
        if (it->second.lastFrame != frameCounter_)
            it = locomotion_.erase(it);
        else
            ++it;
    }
}

void ecs_animation::applyLayers(flecs::entity entity, const ModelAsset& model,
                                float deltaTime, ModelLocalPose& base) {
    if (!entity.has<ecs::AnimationLayers>()) return;
    // get_mut auf eine VORHANDENE Component verschiebt die Entity nicht; nur
    // ein set()/add() auf eine fehlende wuerde das tun.
    ecs::AnimationLayers& layers = entity.get_mut<ecs::AnimationLayers>();

    for (ecs::AnimationLayer& layer : layers.layers) {
        // Gewicht zum Ziel fahren. Ohne diese Rampe springt ein zugeschaltetes
        // Layer hart in die Pose.
        if (layer.fadeSeconds <= 0.0f) {
            layer.weight = layer.targetWeight;
        } else {
            const float step = std::max(0.0f, deltaTime) / layer.fadeSeconds;
            layer.weight += glm::clamp(layer.targetWeight - layer.weight, -step, step);
        }
        layer.weight = glm::clamp(layer.weight, 0.0f, 1.0f);

        if (layer.weight <= 1e-4f || layer.clip.empty()) continue;
        if (!ModelLibrary::findClip(model, layer.clip)) {
            static std::unordered_set<std::string> warnedLayerClips;
            if (warnedLayerClips.insert(layer.clip).second)
                std::cerr << "[ecs_animation] Layer '" << layer.name << "': Clip '"
                          << layer.clip << "' fehlt im Rig — Layer bleibt aus.\n";
            continue;
        }

        layer.timeSeconds += std::max(0.0f, deltaTime) * layer.speed;

        // Maskennamen einmalig in einen Index aufloesen.
        if (layer.maskIndex == -2) {
            layer.maskIndex = -1;
            for (size_t m = 0; m < layers.masks.size(); ++m) {
                if (layers.masks[m].name == layer.mask) {
                    layer.maskIndex = static_cast<int>(m);
                    break;
                }
            }
            if (layer.maskIndex < 0)
                std::cerr << "[ecs_animation] Layer '" << layer.name << "': Maske '"
                          << layer.mask << "' nicht im Blatt — gilt fuer den "
                          << "ganzen Koerper.\n";
        }

        const std::vector<float>* mask = &kWholeBody;
        if (layer.maskIndex >= 0) {
            ecs::AnimationMask& entry = layers.masks[static_cast<size_t>(layer.maskIndex)];
            if (!entry.resolved) {
                // Erst hier moeglich: der Lade-Worker kannte das Rig nicht.
                entry.nodeWeight = ModelLibrary::buildNodeMask(
                    model, entry.roots, entry.includeChildren, entry.falloff);
                entry.resolved = true;
            }
            // Leere Maske bedeutet "Wurzel nicht gefunden". Den Layer dann auf
            // den ganzen Koerper zu legen waere schlimmer als ihn auszulassen.
            if (entry.nodeWeight.empty()) continue;
            mask = &entry.nodeWeight;
        }

        ModelLibrary::samplePose(model, layer.clip, layer.timeSeconds, layer.loop,
                                 layerScratch_);

        if (layer.mode == ecs::AnimationBlendMode::Additive) {
            if (layer.reference.empty())
                ModelLibrary::bindPose(model, referenceScratch_);
            else
                ModelLibrary::samplePose(model, layer.reference, 0.0f, false,
                                         referenceScratch_);
            ModelLibrary::blendAdditive(base, layerScratch_, referenceScratch_,
                                        *mask, layer.weight);
        } else {
            ModelLibrary::blendMasked(base, layerScratch_, *mask, layer.weight);
        }
    }
}

void ecs_animation::applyFootIk(ecs::FootIk& ik, const ModelAsset& model,
                                const ecs::Transformation& transform,
                                bool grounded, ModelPoseScratch& pose,
                                float deltaTime) {
    // Gewicht so oder so fahren: in der Luft soll die IK ausblenden, nicht
    // abrupt aussetzen.
    const float wanted = (grounded && ik.enabled && !ik.resolveFailed) ? ik.weight : 0.0f;
    ik.activeWeight = approach(ik.activeWeight, wanted,
                               std::max(0.02f, ik.blendSeconds), deltaTime);
    if (ik.activeWeight <= 1e-3f || ik.resolveFailed || !chunkManager_) return;

    // Gelenknamen einmalig in Indizes aufloesen.
    if (ik.hipNode == -2) {
        ik.hipNode = ModelLibrary::findNode(model, ik.hip);
        for (int leg = 0; leg < 2; ++leg) {
            ik.thighNode[leg] = ModelLibrary::findNode(model, ik.thigh[leg]);
            ik.calfNode[leg]  = ModelLibrary::findNode(model, ik.calf[leg]);
            ik.footNode[leg]  = ModelLibrary::findNode(model, ik.foot[leg]);
        }
        const int required[] = {ik.hipNode,
                                ik.thighNode[0], ik.calfNode[0], ik.footNode[0],
                                ik.thighNode[1], ik.calfNode[1], ik.footNode[1]};
        for (const int node : required) {
            if (node < 0) {
                std::cerr << "[ecs_animation] Fuss-IK: Gelenk fehlt im Rig "
                          << model.path << " — IK bleibt aus.\n";
                ik.resolveFailed = true;
                return;
            }
            // Nodes mit authored matrix ignorieren die TRS-Pose komplett
            // (siehe rebuildGlobalMatrices) — IK waere dort still wirkungslos.
            if (model.nodes[static_cast<size_t>(node)].hasMatrixTransform) {
                std::cerr << "[ecs_animation] Fuss-IK: Gelenk '"
                          << model.nodes[static_cast<size_t>(node)].name
                          << "' hat eine feste glTF-Matrix und laesst sich nicht "
                          << "verbiegen — IK bleibt aus.\n";
                ik.resolveFailed = true;
                return;
            }
        }
    }

    const auto& global = pose.globalMatrices;
    if (global.size() != model.nodes.size()) return;

    // ── 1. Referenzboden unter der Figur ──────────────────────────────────
    // Die Korrektur arbeitet RELATIV zu dieser Hoehe. Dadurch muss nirgends
    // bekannt sein, wie hoch das Modell in seinem Collider haengt oder wo im
    // Rig die Sohle sitzt — und auf flachem Boden ist die Korrektur garantiert
    // null, die IK kann dort also nichts verschlimmern.
    const auto groundUnder = [this](const glm::vec3& from, float up, float down,
                                    float& outY, glm::vec3& outNormal) {
        int bx, by, bz, nx, ny, nz;
        float distance = 0.0f;
        const glm::vec3 origin = from + glm::vec3(0.0f, up, 0.0f);
        if (!chunkManager_->raycastBlock(origin, glm::vec3(0.0f, -1.0f, 0.0f),
                                         up + down, bx, by, bz, nx, ny, nz,
                                         &distance))
            return false;
        outY = origin.y - distance;
        const glm::vec3 normal(static_cast<float>(nx), static_cast<float>(ny),
                               static_cast<float>(nz));
        outNormal = glm::dot(normal, normal) > 0.5f ? glm::normalize(normal)
                                                    : glm::vec3(0.0f, 1.0f, 0.0f);
        return true;
    };

    float rootGroundY = 0.0f;
    glm::vec3 rootNormal(0.0f, 1.0f, 0.0f);
    // Der Entity-Ursprung liegt in der Collider-Mitte, also deutlich ueber dem
    // Boden — der Strahl braucht entsprechend Reichweite.
    if (!groundUnder(transform.position, ik.probeUp, ik.probeUp + ik.maxDrop + 4.0f,
                     rootGroundY, rootNormal)) {
        // Kein Voxel darunter (ausserhalb des Nahbands oder Chunk noch nicht
        // geladen). Lieber nichts korrigieren als auf Verdacht.
        ik.activeWeight = approach(ik.activeWeight, 0.0f,
                                   std::max(0.02f, ik.blendSeconds), deltaTime);
        return;
    }

    // ── 2. Boden unter jedem Fuss ─────────────────────────────────────────
    // Der Voxel-Raycast sieht genau das, was auch TerrainResolution als Boden
    // benutzt (gleiche Block- und Teilwuerfel-Pruefung), kennt Spieler-Edits
    // und kostet nur wenige DDA-Schritte.
    float desiredY[2]{0.0f, 0.0f};
    bool  hit[2]{false, false};
    glm::vec3 footWorld[2];
    for (int leg = 0; leg < 2; ++leg) {
        const glm::vec3 footModel =
            glm::vec3(global[static_cast<size_t>(ik.footNode[leg])][3]);
        footWorld[leg] = modelToWorld(transform, footModel);

        float footGroundY = 0.0f;
        glm::vec3 normal(0.0f, 1.0f, 0.0f);
        hit[leg] = groundUnder(footWorld[leg], ik.probeUp,
                               ik.probeUp + ik.maxDrop + 1.0f, footGroundY, normal);
        if (hit[leg]) {
            // Nur der UNTERSCHIED zum Referenzboden wird ausgeglichen.
            const float delta = glm::clamp(
                (footGroundY - rootGroundY) + ik.footOffset, -ik.maxDrop, ik.maxRise);
            desiredY[leg] = footWorld[leg].y + delta;
            // Voxel-Oberseiten sind achsenparallel, die Normale ist also fast
            // immer (0,1,0) und die Fussneigung damit die Identitaet. Der Pfad
            // bleibt trotzdem drin: sobald es schraege Flaechen gibt, greift er.
            ik.legNormal[leg] = normal;
        } else {
            desiredY[leg] = footWorld[leg].y; // keine Korrektur
            ik.legNormal[leg] = glm::vec3(0.0f, 1.0f, 0.0f);
        }

        // Glaetten, sonst springt der Fuss an jeder Halbblock-Kante.
        if (!ik.legPrimed[leg]) {
            ik.legTargetY[leg] = desiredY[leg];
            ik.legPrimed[leg] = true;
        } else {
            ik.legTargetY[leg] = approach(ik.legTargetY[leg], desiredY[leg],
                                          ik.blendSeconds, deltaTime);
        }
    }

    // ── 3. Huefte absenken ────────────────────────────────────────────────
    // Muss ein Fuss tiefer, senkt sich das Becken mit — sonst ueberstreckt das
    // andere Bein und der Charakter sieht aus wie auf Stelzen.
    float wantedHipOffset = 0.0f;
    for (int leg = 0; leg < 2; ++leg) {
        if (!hit[leg]) continue;
        wantedHipOffset = std::min(wantedHipOffset,
                                   ik.legTargetY[leg] - footWorld[leg].y);
    }
    wantedHipOffset = glm::clamp(wantedHipOffset, -ik.maxDrop, 0.0f) * ik.activeWeight;
    ik.hipOffset = approach(ik.hipOffset, wantedHipOffset, ik.blendSeconds, deltaTime);

    if (std::fabs(ik.hipOffset) > 1e-5f) {
        const glm::vec3 shiftModel =
            worldDirToModel(transform, glm::vec3(0.0f, ik.hipOffset, 0.0f));
        const int hipParent = model.nodes[static_cast<size_t>(ik.hipNode)].parent;
        const glm::quat parentRotation = hipParent >= 0
            ? ik::rotationOf(global[static_cast<size_t>(hipParent)])
            : glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
        pose.translations[static_cast<size_t>(ik.hipNode)] +=
            glm::inverse(parentRotation) * shiftModel;
        // Die Beine haengen an der Huefte: erst neu aufbauen, dann IK rechnen.
        ModelLibrary::rebuildGlobalMatrices(model, pose);
    }

    // ── 4. Zwei-Bone-IK je Bein ───────────────────────────────────────────
    const float maxBendRad = glm::radians(ik.maxKneeBendDeg);
    const float maxRollRad = glm::radians(ik.maxFootRollDeg);
    for (int leg = 0; leg < 2; ++leg) {
        const size_t thighNode = static_cast<size_t>(ik.thighNode[leg]);
        const size_t calfNode  = static_cast<size_t>(ik.calfNode[leg]);
        const size_t footNode  = static_cast<size_t>(ik.footNode[leg]);

        const glm::vec3 hipPos  = glm::vec3(global[thighNode][3]);
        const glm::vec3 kneePos = glm::vec3(global[calfNode][3]);
        const glm::vec3 footPos = glm::vec3(global[footNode][3]);

        // Ziel in Weltkoordinaten: gleiche X/Z wie der Fuss, nur die Hoehe
        // korrigiert — und nur anteilig am aktuellen IK-Gewicht.
        const float correction =
            (ik.legTargetY[leg] - modelToWorld(transform, footPos).y) * ik.activeWeight;
        if (std::fabs(correction) < 1e-4f) continue;
        const glm::vec3 targetModel =
            footPos + worldDirToModel(transform, glm::vec3(0.0f, correction, 0.0f));

        const ik::TwoBoneResult solved =
            ik::solveTwoBone(hipPos, kneePos, footPos, targetModel, maxBendRad);
        if (!solved.valid) continue;

        const glm::quat thighGlobal = ik::rotationOf(global[thighNode]);
        const glm::quat calfGlobal  = ik::rotationOf(global[calfNode]);
        const glm::quat footGlobal  = ik::rotationOf(global[footNode]);
        const int thighParent = model.nodes[thighNode].parent;
        const glm::quat thighParentRotation = thighParent >= 0
            ? ik::rotationOf(global[static_cast<size_t>(thighParent)])
            : glm::quat(1.0f, 0.0f, 0.0f, 0.0f);

        // local = inverse(globale Rotation des Elterngelenks) * gewuenschte globale
        const glm::quat thighWanted = solved.rootDelta * thighGlobal;
        pose.rotations[thighNode] =
            glm::normalize(glm::inverse(thighParentRotation) * thighWanted);

        const glm::quat calfWanted = solved.midDelta * solved.rootDelta * calfGlobal;
        pose.rotations[calfNode] =
            glm::normalize(glm::inverse(thighWanted) * calfWanted);

        // Fuss an die Flaechennormale legen (begrenzt), damit die Sohle nicht
        // in die Flaeche schneidet.
        if (maxRollRad > 1e-4f) {
            const glm::vec3 upModel =
                glm::normalize(worldDirToModel(transform, glm::vec3(0.0f, 1.0f, 0.0f)));
            const glm::vec3 normalModel =
                glm::normalize(worldDirToModel(transform, ik.legNormal[leg]));
            const glm::quat roll = ik::rotationBetweenLimited(
                upModel, normalModel, maxRollRad * ik.activeWeight);
            const glm::quat footWanted =
                roll * solved.midDelta * solved.rootDelta * footGlobal;
            pose.rotations[footNode] =
                glm::normalize(glm::inverse(calfWanted) * footWanted);
        } else {
            const glm::quat footWanted =
                solved.midDelta * solved.rootDelta * footGlobal;
            pose.rotations[footNode] =
                glm::normalize(glm::inverse(calfWanted) * footWanted);
        }
    }

    ModelLibrary::rebuildGlobalMatrices(model, pose);
}

void ecs_animation::updatePoses(float deltaTime) {
    if (!world_) return;

    world_->query<ecs::SkeletalAnimationComponent, ecs::SkeletalPose,
                  ecs::ModelComponent, ecs::Transformation>()
        .run([this, deltaTime](flecs::iter& it) {
            while (it.next()) {
                auto animations = it.field<ecs::SkeletalAnimationComponent>(0);
                auto poses      = it.field<ecs::SkeletalPose>(1);
                auto models     = it.field<ecs::ModelComponent>(2);
                auto transforms = it.field<ecs::Transformation>(3);

                for (auto i : it) {
                    const flecs::entity entity = it.entity(i);
                    ecs::SkeletalAnimationComponent& animation = animations[i];
                    ecs::SkeletalPose& state = poses[i];

                    std::shared_ptr<const ModelAsset> model =
                        ModelLibrary::getReadyModel(models[i].handle);
                    if (!model) {
                        state.valid = false;
                        continue;
                    }
                    if (state.model != models[i].handle) {
                        state = ecs::SkeletalPose{};
                        state.model = models[i].handle;
                    }

                    const size_t nodeCount = model->nodes.size();
                    if (state.clip != animation.clip) {
                        // Startpose des Uebergangs ist der zuletzt GEZEIGTE
                        // Stand, nicht der Anfang des alten Clips — damit
                        // bleiben auch schnelle, unterbrochene Wechsel weich.
                        state.from = state.current;
                        state.fadeElapsed = 0.0f;
                        state.transitioning =
                            state.current.translations.size() == nodeCount && nodeCount > 0;
                        state.clip = animation.clip;
                    }

                    animation.timeSeconds += deltaTime * animation.playbackSpeed;

                    // 1. Basisclip abtasten.
                    ModelLibrary::samplePose(*model, animation.clip,
                                             animation.timeSeconds, animation.loop,
                                             baseScratch_);

                    // 2. Cross-Fade von der vorigen Pose herueberziehen.
                    if (state.transitioning) {
                        const float fade = std::max(1e-4f, animation.fadeSeconds);
                        state.fadeElapsed += std::max(0.0f, deltaTime);
                        const float linear = glm::clamp(state.fadeElapsed / fade, 0.0f, 1.0f);
                        // Smoothstep: weicher Anlauf und weiches Ende.
                        const float alpha = linear * linear * (3.0f - 2.0f * linear);
                        ModelLibrary::blendMasked(baseScratch_, state.from,
                                                  kWholeBody, 1.0f - alpha);
                        if (linear >= 1.0f) state.transitioning = false;
                    }

                    // 3. Diesen Stand als Startpunkt des naechsten Uebergangs
                    //    merken — BEWUSST vor den Layern. Sonst brennt ein
                    //    ausgeblendetes Layer in die Basis ein und waere beim
                    //    naechsten Clipwechsel noch da.
                    state.current.translations = baseScratch_.translations;
                    state.current.rotations = baseScratch_.rotations;
                    state.current.scales = baseScratch_.scales;

                    // 4. Layer (getrennte Koerperteile, additive Overlays).
                    applyLayers(entity, *model, deltaTime, baseScratch_);

                    // 5. Globale Matrizen fuer die Palette.
                    ModelLibrary::poseToScratch(baseScratch_, state.pose);
                    ModelLibrary::rebuildGlobalMatrices(*model, state.pose);

                    // 6. Nachbearbeitung auf der fertigen Pose: Fuss-IK
                    //    braucht die globalen Matrizen und baut sie neu auf.
                    if (entity.has<ecs::FootIk>()) {
                        bool grounded = true;
                        if (entity.has<ecs::Rigidbody>())
                            grounded = entity.get<ecs::Rigidbody>().isGrounded;
                        applyFootIk(entity.get_mut<ecs::FootIk>(), *model,
                                    transforms[i], grounded, state.pose, deltaTime);
                    }

                    state.valid = true;
                }
            }
        });
}

void ecs_animation::onRegister(flecs::world& world) {
    world_ = &world;

    // Zero-Term-Treiber wie beim RenderSnapshot: so laeuft die Kette auch dann,
    // wenn in diesem Frame gerade keine Entity die Terms erfuellt, und das
    // Aufraeumen der Laufzeitzustaende greift zuverlaessig.
    //
    // Zwei getrennte Systeme, weil die Reihenfolge zaehlt: erst steht der
    // Zustand (Clip, Tempo, Uebergangszeit), dann wird die Pose daraus gebaut.
    world.system<>("AnimationStateSystem")
        .kind(flecs::OnUpdate)
        .run([this](flecs::iter& it) {
            updateLocomotionStates(static_cast<float>(it.delta_time()));
        });

    world.system<>("AnimationPoseSystem")
        .kind(flecs::OnUpdate)
        .run([this](flecs::iter& it) {
            updatePoses(static_cast<float>(it.delta_time()));
        });
}
