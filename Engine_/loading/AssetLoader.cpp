#include "loading/AssetLoader.h"

#include <stdexcept>
#include <filesystem>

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

    // Skeletal clips werden im glTF selbst gespeichert. Dieses Sheet waehlt
    // den Clip aus und enthaelt nur Playback-Einstellungen.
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
            } catch (...) {}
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
