#include "loading/AssetLoader.h"

#include <stdexcept>
#include <filesystem>
#include <iostream>

#include "core/JsonParser.h"
#include "loading/ComponentRegistry.h"
#include "loading/ValueParsers.h"

// ---------------------------------------------------------------------------
//  JSON-Flattening: aus dem verschachtelten JSON-Baum wird eine flache
//  Key-Wert-Map ("rigidbody.mass" -> 2.0). Alles, was die Registry und die
//  Parser danach lesen, kommt aus dieser Map.
// ---------------------------------------------------------------------------

namespace {

void insertPrimitive(StyleMap& map, const std::string& key, const json::NodePtr& node) {
    if (!node) return;
    switch (node->kind) {
        case json::Node::Kind::Bool:   map[key] = node->b; break;
        case json::Node::Kind::Num: {
            const std::string& s = node->s;
            bool isFloat = (s.find('.') != std::string::npos ||
                            s.find('e') != std::string::npos ||
                            s.find('E') != std::string::npos);
            if (isFloat) map[key] = static_cast<float>(node->n);
            else         map[key] = static_cast<int>(node->n);
            break;
        }
        case json::Node::Kind::Str:    map[key] = node->s; break;
        default: break;
    }
}

void flattenAnimationJson(const json::NodePtr& root, StyleMap& out) {
    if (!root || root->kind != json::Node::Kind::Object) return;

    auto defIt = root->obj.find("default");
    if (defIt != root->obj.end() && defIt->second->kind == json::Node::Kind::Str)
        out["animation.default"] = defIt->second->s;

    auto texIt = root->obj.find("texture");
    if (texIt != root->obj.end() && texIt->second->kind == json::Node::Kind::Object) {
        const auto& t = texIt->second->obj;
        auto get = [&](const std::string& k) -> const json::NodePtr* {
            auto it = t.find(k); return it != t.end() ? &it->second : nullptr;
        };
        if (auto p = get("path"))       { if ((*p)->kind==json::Node::Kind::Str) out["texturePath"] = (*p)->s; }
        if (auto p = get("width"))      { out["textureWidth"]      = static_cast<int>((*p)->n); }
        if (auto p = get("height"))     { out["textureHeight"]     = static_cast<int>((*p)->n); }
        if (auto p = get("frameCount")) { out["textureFrameCount"] = static_cast<int>((*p)->n); }
        if (root->obj.count("texture")) out["useTexture"] = true;
    }

    auto clipsIt = root->obj.find("texture_clips");
    if (clipsIt != root->obj.end() && clipsIt->second->kind == json::Node::Kind::Object) {
        for (auto& [clipName, clipNode] : clipsIt->second->obj) {
            if (!clipNode || clipNode->kind != json::Node::Kind::Object) continue;
            const std::string pfx = "animation." + clipName + ".";
            for (auto& [field, val] : clipNode->obj)
                insertPrimitive(out, pfx + field, val);
        }
    }

    auto soundsIt = root->obj.find("sound_clips");
    if (soundsIt != root->obj.end() && soundsIt->second->kind == json::Node::Kind::Object) {
        for (auto& [clipName, frameMap] : soundsIt->second->obj) {
            if (!frameMap || frameMap->kind != json::Node::Kind::Object) continue;
            if (!frameMap->obj.empty()) {
                const auto& firstVal = frameMap->obj.begin()->second;
                if (firstVal && firstVal->kind == json::Node::Kind::Str)
                    out["animation." + clipName + ".sound"] = firstVal->s;
            }
        }
    }

    // Skeletal clips werden im glTF selbst gespeichert. Dieses Sheet benennt
    // Zustaende ("jog"), ordnet ihnen einen glTF-Clip zu und beschreibt die
    // Wiedergabe. Frueher wurde hier NUR der default-Zustand uebernommen und
    // alle anderen verworfen — Clipnamen standen dadurch hartkodiert im
    // Spielcode. Jetzt wird die ganze Tabelle geflacht.
    auto skeletalClipsIt = root->obj.find("skeletal_clips");
    if (skeletalClipsIt != root->obj.end() &&
        skeletalClipsIt->second &&
        skeletalClipsIt->second->kind == json::Node::Kind::Object) {
        std::string selectedClip;
        if (defIt != root->obj.end() && defIt->second &&
            defIt->second->kind == json::Node::Kind::Str) {
            selectedClip = defIt->second->s;
        } else if (!skeletalClipsIt->second->obj.empty()) {
            selectedClip = skeletalClipsIt->second->obj.begin()->first;
        }
        if (!selectedClip.empty())
            out["skeletalAnimation.default"] = selectedClip;

        static constexpr const char* kClipFields[] = {
            "clip", "speed", "loop", "fade", "groundSpeed", "syncPhase", "role"
        };
        for (const auto& [stateName, stateNode] : skeletalClipsIt->second->obj) {
            if (!stateNode || stateNode->kind != json::Node::Kind::Object) continue;
            const std::string prefix = "skeletalAnimation.clips." + stateName + ".";
            for (const char* field : kClipFields) {
                const auto fieldIt = stateNode->obj.find(field);
                if (fieldIt != stateNode->obj.end())
                    insertPrimitive(out, prefix + field, fieldIt->second);
            }
        }

        // Startwerte der SkeletalAnimationComponent bleiben die des
        // default-Zustands: so laufen Blaetter ohne Zustandssystem (und das
        // aeltere robot_skeletal.json) unveraendert weiter.
        const auto selectedIt = skeletalClipsIt->second->obj.find(selectedClip);
        if (selectedIt != skeletalClipsIt->second->obj.end() && selectedIt->second &&
            selectedIt->second->kind == json::Node::Kind::Object) {
            const auto& fields = selectedIt->second->obj;
            const auto clipIt = fields.find("clip");
            if (clipIt != fields.end() && clipIt->second &&
                clipIt->second->kind == json::Node::Kind::Str)
                out["skeletalAnimation.clip"] = clipIt->second->s;

            const auto speedIt = fields.find("speed");
            if (speedIt != fields.end())
                insertPrimitive(out, "skeletalAnimation.speed", speedIt->second);

            const auto loopIt = fields.find("loop");
            if (loopIt != fields.end())
                insertPrimitive(out, "skeletalAnimation.loop", loopIt->second);

            const auto fadeIt = fields.find("fade");
            if (fadeIt != fields.end())
                insertPrimitive(out, "skeletalAnimation.fade", fadeIt->second);
        }
    }

    // ── Gelenkmasken ────────────────────────────────────────────────────────
    // "bone_masks": { "upper_body": { "roots": ["spine_01"], "children": true,
    //                                 "falloff": 0.25 } }
    const auto masksIt = root->obj.find("bone_masks");
    if (masksIt != root->obj.end() && masksIt->second &&
        masksIt->second->kind == json::Node::Kind::Object) {
        for (const auto& [maskName, maskNode] : masksIt->second->obj) {
            if (!maskNode || maskNode->kind != json::Node::Kind::Object) continue;
            const std::string prefix = "animationMasks." + maskName + ".";
            const auto rootsIt = maskNode->obj.find("roots");
            if (rootsIt != maskNode->obj.end() && rootsIt->second &&
                rootsIt->second->kind == json::Node::Kind::Array) {
                int rootIndex = 0;
                for (const auto& item : rootsIt->second->arr)
                    insertPrimitive(out, prefix + "roots." + std::to_string(rootIndex++),
                                    item);
            }
            static constexpr const char* kMaskFields[] = {"children", "falloff"};
            for (const char* field : kMaskFields) {
                const auto fieldIt = maskNode->obj.find(field);
                if (fieldIt != maskNode->obj.end())
                    insertPrimitive(out, prefix + field, fieldIt->second);
            }
        }
    }

    // ── Kopfdrehung und Kurvenneigung ───────────────────────────────────────
    const auto lookIt = root->obj.find("head_look_at");
    if (lookIt != root->obj.end() && lookIt->second &&
        lookIt->second->kind == json::Node::Kind::Object) {
        static constexpr const char* kLookFields[] = {
            "enabled", "head", "neck", "neckShare", "maxYawDeg", "maxPitchDeg",
            "smoothSeconds", "radius", "weight"
        };
        for (const char* field : kLookFields) {
            const auto fieldIt = lookIt->second->obj.find(field);
            if (fieldIt != lookIt->second->obj.end())
                insertPrimitive(out, std::string("headLookAt.") + field, fieldIt->second);
        }
    }

    const auto leanIt = root->obj.find("torso_lean");
    if (leanIt != root->obj.end() && leanIt->second &&
        leanIt->second->kind == json::Node::Kind::Object) {
        static constexpr const char* kLeanFields[] = {
            "enabled", "maxLeanDeg", "degPerYawRate", "smoothSeconds", "weight"
        };
        for (const char* field : kLeanFields) {
            const auto fieldIt = leanIt->second->obj.find(field);
            if (fieldIt != leanIt->second->obj.end())
                insertPrimitive(out, std::string("torsoLean.") + field, fieldIt->second);
        }
        const auto spineIt = leanIt->second->obj.find("spine");
        if (spineIt != leanIt->second->obj.end() && spineIt->second &&
            spineIt->second->kind == json::Node::Kind::Array) {
            int spineIndex = 0;
            for (const auto& item : spineIt->second->arr)
                insertPrimitive(out, "torsoLean.spine." + std::to_string(spineIndex++),
                                item);
        }
    }

    // ── Fuss-IK ─────────────────────────────────────────────────────────────
    // "foot_ik": { "hip": "pelvis",
    //              "legs": [ {"thigh":"thigh_l","calf":"calf_l","foot":"foot_l"},
    //                        {"thigh":"thigh_r","calf":"calf_r","foot":"foot_r"} ],
    //              "maxDrop": 0.8, ... }
    const auto footIkIt = root->obj.find("foot_ik");
    if (footIkIt != root->obj.end() && footIkIt->second &&
        footIkIt->second->kind == json::Node::Kind::Object) {
        static constexpr const char* kFootIkFields[] = {
            "enabled", "hip", "probeUp", "maxDrop", "maxRise", "footOffset",
            "maxKneeBendDeg", "maxFootRollDeg", "blendSeconds", "weight"
        };
        for (const char* field : kFootIkFields) {
            const auto fieldIt = footIkIt->second->obj.find(field);
            if (fieldIt != footIkIt->second->obj.end())
                insertPrimitive(out, std::string("footIk.") + field, fieldIt->second);
        }
        const auto legsIt = footIkIt->second->obj.find("legs");
        if (legsIt != footIkIt->second->obj.end() && legsIt->second &&
            legsIt->second->kind == json::Node::Kind::Array) {
            int legIndex = 0;
            for (const auto& legNode : legsIt->second->arr) {
                if (!legNode || legNode->kind != json::Node::Kind::Object) {
                    ++legIndex;
                    continue;
                }
                const std::string prefix =
                    "footIk.legs." + std::to_string(legIndex) + ".";
                static constexpr const char* kLegFields[] = {"thigh", "calf", "foot"};
                for (const char* field : kLegFields) {
                    const auto fieldIt = legNode->obj.find(field);
                    if (fieldIt != legNode->obj.end())
                        insertPrimitive(out, prefix + field, fieldIt->second);
                }
                ++legIndex;
            }
        }
    }

    // ── Layer-Stapel ────────────────────────────────────────────────────────
    // "layers": [ { "name": "upper", "mask": "upper_body", "blend": "override",
    //               "weight": 0.0 } ]  — Reihenfolge = Mischreihenfolge.
    const auto layersIt = root->obj.find("layers");
    if (layersIt != root->obj.end() && layersIt->second &&
        layersIt->second->kind == json::Node::Kind::Array) {
        int layerIndex = 0;
        for (const auto& layerNode : layersIt->second->arr) {
            if (!layerNode || layerNode->kind != json::Node::Kind::Object) {
                ++layerIndex;
                continue;
            }
            const std::string prefix =
                "animationLayers." + std::to_string(layerIndex) + ".";
            static constexpr const char* kLayerFields[] = {
                "name", "clip", "reference", "mask", "blend", "driver",
                "weight", "fade", "speed", "loop"
            };
            for (const char* field : kLayerFields) {
                const auto fieldIt = layerNode->obj.find(field);
                if (fieldIt != layerNode->obj.end())
                    insertPrimitive(out, prefix + field, fieldIt->second);
            }
            ++layerIndex;
        }
    }
}

void flattenEntityJson(const json::NodePtr& root, StyleMap& out, const std::string& basePath) {
    if (!root || root->kind != json::Node::Kind::Object) return;

    for (auto& [key, val] : root->obj) {
        if (!val) continue;

        if (key == "model" && val->kind == json::Node::Kind::Str) {
            std::filesystem::path modelPath(val->s);
            const bool assetRooted = val->s.rfind("assets/", 0) == 0 ||
                                     val->s.rfind("assets\\", 0) == 0;
            if (modelPath.is_relative() && !assetRooted)
                modelPath = std::filesystem::path(basePath).parent_path() / modelPath;
            out["model"] = modelPath.lexically_normal().string();
            continue;
        }

        if (key == "transform" && val->kind == json::Node::Kind::Object) {
            for (auto& [tk, tv] : val->obj) {
                if (tk == "scale" && tv && tv->kind == json::Node::Kind::Object) {
                    for (auto& [sk, sv] : tv->obj)
                        insertPrimitive(out, "scale." + sk, sv);
                } else {
                    insertPrimitive(out, tk, tv);
                }
            }
            continue;
        }

        if (key == "animation" && val->kind == json::Node::Kind::Str) {
            try {
                std::string animPath = val->s;
                bool isAbsOrAssets = animPath.rfind("assets/", 0) == 0 ||
                                     (!animPath.empty() && (animPath[0]=='/' || animPath[0]=='\\')) ||
                                     (animPath.size()>1 && animPath[1]==':');
                if (!isAbsOrAssets) {
                    auto slash = basePath.find_last_of("/\\");
                    if (slash != std::string::npos)
                        animPath = basePath.substr(0, slash + 1) + animPath;
                }
                json::NodePtr animRoot = json::parseFile(animPath);
                flattenAnimationJson(animRoot, out);
            } catch (const std::exception& e) {
                // Vorher wurde hier still geschluckt: ein fehlendes oder
                // kaputtes Animationsblatt liess den Clipnamen leer, und
                // evaluateGlobalPose fiel stumm auf animations.front() (die
                // T-Pose) zurueck. Unauffindbar ohne Meldung.
                std::cerr << "[AssetLoader] Animationsblatt '" << val->s
                          << "' nicht ladbar: " << e.what()
                          << " — Entity bleibt ohne Clip.\n";
            }
            continue;
        }

        if (key == "textures" && val->kind == json::Node::Kind::Array) {
            int idx = 0;
            for (auto& texNode : val->arr) {
                if (!texNode || texNode->kind != json::Node::Kind::Object) { ++idx; continue; }
                const std::string pfx = "textures." + std::to_string(idx) + ".";
                for (auto& [tk, tv] : texNode->obj)
                    insertPrimitive(out, pfx + tk, tv);
                ++idx;
            }
            out["useTexture"] = true;
            continue;
        }

        if (key == "collision" && val->kind == json::Node::Kind::Object) {
            // Schema: "collision": { "colliders": [ { types:[...], layer, mask:[...],
            //          box:{ width,height,depth, offset:{x,y,z} } }, ... ] }
            auto cit = val->obj.find("colliders");
            if (cit != val->obj.end() && cit->second &&
                cit->second->kind == json::Node::Kind::Array) {
                int idx = 0;
                for (auto& colNode : cit->second->arr) {
                    if (!colNode || colNode->kind != json::Node::Kind::Object) { ++idx; continue; }
                    const std::string pfx = "collision.collider." + std::to_string(idx) + ".";
                    for (auto& [ck, cv] : colNode->obj) {
                        if (!cv) continue;
                        if ((ck == "types" || ck == "mask") && cv->kind == json::Node::Kind::Array) {
                            std::string joined;
                            for (auto& item : cv->arr) {
                                if (!item || item->kind != json::Node::Kind::Str) continue;
                                if (!joined.empty()) joined += '|';
                                joined += item->s;
                            }
                            out[pfx + ck] = joined;
                        }
                        else if (ck == "box" && cv->kind == json::Node::Kind::Object) {
                            for (auto& [bk, bv] : cv->obj) {
                                if (bk == "offset" && bv && bv->kind == json::Node::Kind::Object) {
                                    for (auto& [ok, ov] : bv->obj)
                                        insertPrimitive(out, pfx + "box.offset." + ok, ov);
                                } else {
                                    insertPrimitive(out, pfx + "box." + bk, bv);
                                }
                            }
                        }
                        else {
                            insertPrimitive(out, pfx + ck, cv);
                        }
                    }
                    ++idx;
                }
            }
            continue;
        }

        if (val->kind == json::Node::Kind::Object) {
            for (auto& [sk, sv] : val->obj)
                insertPrimitive(out, key + "." + sk, sv);
        } else {
            insertPrimitive(out, key, val);
        }
    }
}

} // anonymous namespace


// ---------------------------------------------------------------------------
//  AssetLoader
// ---------------------------------------------------------------------------

StyleMap AssetLoader::entityJsonToStyleMap(const std::string& jsonFilePath) const {
    json::NodePtr root = json::parseFile(jsonFilePath);
    StyleMap result;
    flattenEntityJson(root, result, jsonFilePath);
    return result;
}

EntityResources AssetLoader::loadEntity(const std::string& jsonFilePath) const {
    // Ab hier ist das Format egal: die ComponentRegistry entscheidet anhand der
    // registrierten Bindings, welche Components aus der flachen Map entstehen.
    return ComponentRegistry::parse(entityJsonToStyleMap(jsonFilePath));
}

SceneResources AssetLoader::loadScene(const std::string& filePath) const {
    StyleMap styleMap = loadStyleFile(filePath);

    SceneParser         sceneParser{StyleValueReader{styleMap}};
    SceneEntitiesParser entitiesParser{styleMap};

    SceneResources result;
    result.sceneName = sceneParser.parseSceneName();
    result.gravity   = sceneParser.parseGravity();
    result.entities  = entitiesParser.parse();
    return result;
}

StyleMap AssetLoader::loadStyleFile(const std::string& filePath) const {
    if (filePath.empty())
        throw std::runtime_error("AssetLoader: Leerer Dateipfad uebergeben.");
    return StyleParser::parseFile(filePath);
}
