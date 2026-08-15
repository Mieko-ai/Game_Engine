#include "resources/JsonEntityLoader.h"
#include "resources/Parsers.h"
#include "core/JsonParser.h"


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
}

void flattenEntityJson(const json::NodePtr& root, StyleMap& out, const std::string& basePath) {
    if (!root || root->kind != json::Node::Kind::Object) return;

    for (auto& [key, val] : root->obj) {
        if (!val) continue;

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


StyleMap JsonEntityLoader::jsonToStyleMap(const std::string& filePath) const {
    json::NodePtr root = json::parseFile(filePath);
    StyleMap result;
    flattenEntityJson(root, result, filePath);
    return result;
}

EntityResources JsonEntityLoader::load(const std::string& jsonFilePath) const {
    StyleMap styleMap = jsonToStyleMap(jsonFilePath);

    StyleResourceParser styleParser;
    StylesheetResourses styleRes = styleParser.parse(styleMap);

    EntityResources res;
    res.mesh_handle                = styleRes.mesh_handle;
    res.shaderID                   = styleRes.shaderID;
    res.color                      = styleRes.color;
    if (styleRes.group && !styleRes.group->empty())  res.group = styleRes.group;
    if (styleRes.name  && !styleRes.name->empty())   res.name  = styleRes.name;
    res.scale                      = styleRes.scale;
    res.visible                    = styleRes.visible;
    res.useTexture                 = styleRes.useTexture;
    res.texture_handle             = styleRes.texture_handle;
    res.multi_texture_component    = styleRes.multi_texture;
    res.animationSet               = styleRes.animationSet;
    res.animationSoundPaths        = styleRes.animationSoundPaths;
    res.behavior                   = styleRes.behavior;
    res.health                     = styleRes.health;
    res.rigidbody                  = styleRes.rigidbody;
    res.colliders                  = styleRes.colliders;
    return res;
}
