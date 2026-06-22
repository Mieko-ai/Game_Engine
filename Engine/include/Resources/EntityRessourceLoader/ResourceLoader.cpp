#include "ResourceLoader.h"
#include "Parsers.h"
#include "core/JsonParser.h"
#include <fstream>
#include <sstream>
#include <stdexcept>


// ─────────────────────────────────────────────────────────────────────────────
//  ResourceLoader
// ─────────────────────────────────────────────────────────────────────────────

OptionsheetRessourses ResourceLoader::loadOptions(const std::string& filePath) const {

    StyleMap styleMap = loadAndValidateFile(filePath);
    return m_optionsParser.parse(styleMap);
}
StylesheetResourses ResourceLoader::loadStyle(const std::string& filePath) const {

    StyleMap styleMap = loadAndValidateFile(filePath);

    return m_styleParser.parse(styleMap);
}

SceneResources ResourceLoader::loadSzenen(const std::string& filePath) const {

    StyleMap styleMap = loadAndValidateFile(filePath);

    SceneParser         sceneParser{StyleValueReader{styleMap}};
    SceneEntitiesParser entitiesParser{styleMap};

    SceneResources result;
    result.sceneName = sceneParser.parseSceneName();
    result.gravity   = sceneParser.parseGravity();
    result.entities  = entitiesParser.parse();


    return result;
}

StyleMap ResourceLoader::loadAndValidateFile(const std::string& filePath) const {
    if (filePath.empty()) {
        throw std::runtime_error("ResourceLoader: Leerer Dateipfad übergeben.");
    }
    return StyleParser::parseFile(filePath);
}

// ─────────────────────────────────────────────────────────────────────────────
//  JSON → StyleMap Konverter (entity-spezifisch)
// ─────────────────────────────────────────────────────────────────────────────

namespace {

// Fügt einen Knoten als StyleValue in die Map ein (primitive Typen).
void insertPrimitive(StyleMap& map, const std::string& key, const json::NodePtr& node) {
    if (!node) return;
    switch (node->kind) {
        case json::Node::Kind::Bool:   map[key] = node->b; break;
        case json::Node::Kind::Num: {
            // Ganzzahl vs. Fließkomma anhand des String-Literals entscheiden
            const std::string& s = node->s;
            bool isFloat = (s.find('.') != std::string::npos ||
                            s.find('e') != std::string::npos ||
                            s.find('E') != std::string::npos);
            if (isFloat) map[key] = static_cast<float>(node->n);
            else         map[key] = static_cast<int>(node->n);
            break;
        }
        case json::Node::Kind::Str:    map[key] = node->s; break;
        default: break; // Null, Object, Array: nicht direkt einfügen
    }
}

// Flacht das Animations-JSON ab.
// player_events_01.json → StyleMap-Schlüssel die AnimationParser erwartet.
void flattenAnimationJson(const json::NodePtr& root, StyleMap& out) {
    if (!root || root->kind != json::Node::Kind::Object) return;

    // "default" → "animation.default"
    auto defIt = root->obj.find("default");
    if (defIt != root->obj.end() && defIt->second->kind == json::Node::Kind::Str)
        out["animation.default"] = defIt->second->s;

    // "texture" → texturePath, textureWidth, textureHeight, textureFrameCount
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

    // "texture_clips" → "animation.<clip>.<field>"
    auto clipsIt = root->obj.find("texture_clips");
    if (clipsIt != root->obj.end() && clipsIt->second->kind == json::Node::Kind::Object) {
        for (auto& [clipName, clipNode] : clipsIt->second->obj) {
            if (!clipNode || clipNode->kind != json::Node::Kind::Object) continue;
            const std::string pfx = "animation." + clipName + ".";
            for (auto& [field, val] : clipNode->obj)
                insertPrimitive(out, pfx + field, val);
        }
    }

    // "sound_clips" → "animation.<clip>.sound" (erster Eintrag je Clip)
    auto soundsIt = root->obj.find("sound_clips");
    if (soundsIt != root->obj.end() && soundsIt->second->kind == json::Node::Kind::Object) {
        for (auto& [clipName, frameMap] : soundsIt->second->obj) {
            if (!frameMap || frameMap->kind != json::Node::Kind::Object) continue;
            // Ersten Frame-Sound als Clip-Sound verwenden
            if (!frameMap->obj.empty()) {
                const auto& firstVal = frameMap->obj.begin()->second;
                if (firstVal && firstVal->kind == json::Node::Kind::Str)
                    out["animation." + clipName + ".sound"] = firstVal->s;
            }
        }
    }
}

// Flacht das Entity-JSON ab mit entity-spezifischen Schlüssel-Transformationen.
void flattenEntityJson(const json::NodePtr& root, StyleMap& out,
                       const std::string& basePath) {
    if (!root || root->kind != json::Node::Kind::Object) return;

    for (auto& [key, val] : root->obj) {
        if (!val) continue;

        // "transform" → Wrapper entfernen, Kinder direkt übernehmen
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

        // "animation": Pfad zur Animations-JSON-Datei → laden und mergen
        if (key == "animation" && val->kind == json::Node::Kind::Str) {
            try {
                std::string animPath = val->s;
                // Relativer Pfad: relativ zum Verzeichnis der Entity-Datei auflösen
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
            } catch (...) { /* Animations-Datei nicht gefunden – ignorieren */ }
            continue;
        }

        // "collision" → boxes/mask speziell behandeln
        if (key == "collision" && val->kind == json::Node::Kind::Object) {
            for (auto& [ck, cv] : val->obj) {
                if (!cv) continue;
                // "mask" Array → pipe-getrennter String
                if (ck == "mask" && cv->kind == json::Node::Kind::Array) {
                    std::string joined;
                    for (auto& item : cv->arr) {
                        if (!item || item->kind != json::Node::Kind::Str) continue;
                        if (!joined.empty()) joined += '|';
                        joined += item->s;
                    }
                    out["collision.mask"] = joined;
                }
                // "boxes" Array → "collision.box.N.*"
                else if (ck == "boxes" && cv->kind == json::Node::Kind::Array) {
                    int idx = 0;
                    for (auto& boxNode : cv->arr) {
                        if (!boxNode || boxNode->kind != json::Node::Kind::Object) { ++idx; continue; }
                        const std::string pfx = "collision.box." + std::to_string(idx) + ".";
                        for (auto& [bk, bv] : boxNode->obj) {
                            if (bk == "offset" && bv && bv->kind == json::Node::Kind::Object) {
                                for (auto& [ok, ov] : bv->obj)
                                    insertPrimitive(out, pfx + "offset." + ok, ov);
                            } else {
                                insertPrimitive(out, pfx + bk, bv);
                            }
                        }
                        ++idx;
                    }
                }
                else {
                    insertPrimitive(out, "collision." + ck, cv);
                }
            }
            continue;
        }

        // Alle anderen Werte: direkt einfügen
        if (val->kind == json::Node::Kind::Object) {
            for (auto& [sk, sv] : val->obj)
                insertPrimitive(out, key + "." + sk, sv);
        } else {
            insertPrimitive(out, key, val);
        }
    }
}

} // anonymous namespace

StyleMap ResourceLoader::loadEntityJsonAsStyleMap(const std::string& filePath) const {
    json::NodePtr root = json::parseFile(filePath);
    StyleMap result;
    flattenEntityJson(root, result, filePath);
    return result;
}

// ─────────────────────────────────────────────────────────────────────────────
//  EntityResources laden
// ─────────────────────────────────────────────────────────────────────────────

EntityResources ResourceLoader::loadEntity(const std::string& filePath) const {
    StyleMap styleMap = loadEntityJsonAsStyleMap(filePath);

    StylesheetResourses styleRes = m_styleParser.parse(styleMap);
    OptionsheetRessourses optRes = m_optionsParser.parse(styleMap);

    EntityResources res;
    res.mesh_handle         = styleRes.mesh_handle;
    res.shaderID            = styleRes.shaderID;
    res.color               = styleRes.color;
    if (styleRes.group && !styleRes.group->empty())  res.group = styleRes.group;
    if (styleRes.name  && !styleRes.name->empty())   res.name  = styleRes.name;
    res.scale               = styleRes.scale * optRes.scale;
    res.visible             = optRes.visible;
    res.useTexture          = styleRes.useTexture;
    res.texture_handle      = styleRes.texture_handle;
    res.animationSet        = styleRes.animationSet;
    res.animationSoundPaths = styleRes.animationSoundPaths;
    res.behavior            = styleRes.behavior;
    res.health              = styleRes.health;
    res.rigidbody           = optRes.rigidbody;
    res.collision_body      = optRes.collision_body;
    return res;
}


// ─────────────────────────────────────────────────────────────────────────────
//  OptionsResourceParser
// ──────────────────────────────────────────────────────────────   ───────────────

OptionsheetRessourses OptionsResourceParser::parse(const StyleMap& styleMap) const {
    OptionsheetRessourses res;
    res.styleSheet_file = parseStylesheetReference(styleMap);
    res.visible         = parseVisibility(styleMap);
    res.scale           = parseScale(styleMap);
    res.rigidbody       = parsePhysics(styleMap);
    res.collision_body  = parseCollision(styleMap);
    return res;
}

std::string OptionsResourceParser::parseStylesheetReference(const StyleMap& styleMap) const {
    StyleValueReader reader(styleMap);
    return reader.readString("stylesheet").value_or("");
}

bool OptionsResourceParser::parseVisibility(const StyleMap& styleMap) const {
    StyleValueReader reader(styleMap);
    return reader.readBool("visible").value_or(true);
}

glm::vec3 OptionsResourceParser::parseScale(const StyleMap& styleMap) const {
    return ScaleParser(StyleValueReader(styleMap)).parse();
}

std::optional<ecs::Rigidbody> OptionsResourceParser::parsePhysics(const StyleMap& styleMap) const {
    return PhysicsResourceParser(StyleValueReader(styleMap)).parse();
}

std::optional<ecs::CollisionBody> OptionsResourceParser::parseCollision(const StyleMap& styleMap) const {
    return CollisionResourceParser(StyleValueReader(styleMap)).parse();
}


// ─────────────────────────────────────────────────────────────────────────────
//  StyleResourceParser
// ─────────────────────────────────────────────────────────────────────────────

StylesheetResourses StyleResourceParser::parse(const StyleMap& styleMap) const {
    StylesheetResourses res;
    res.mesh_handle    = parseMesh      (styleMap);
    res.shaderID       = parseShader    (styleMap);
    res.texture_handle = parseTexture   (styleMap);
    res.color          = parseColor     (styleMap);
    res.scale          = parseScale     (styleMap);
    res.useTexture     = parseUseTexture(styleMap);
    res.group          = parseGroup     (styleMap);
    res.behavior       = parseBehavior  (styleMap);
    res.health         = parseHealth    (styleMap);
    auto animResult    = parseAnimation (styleMap);
    res.animationSet   = std::move(animResult.animationSet);
    res.animationSoundPaths = std::move(animResult.soundPaths);
    return res;
}

std::optional<float> StyleResourceParser::parseHealth(const StyleMap& styleMap) const {
    return StyleValueReader(styleMap).readNumeric("health");
}

MeshHandle StyleResourceParser::parseMesh(const StyleMap& styleMap) const {
    return MeshParser(StyleValueReader(styleMap)).parse();
}

ShaderType StyleResourceParser::parseShader(const StyleMap& styleMap) const {
    return ShaderParser(StyleValueReader(styleMap)).parse();
}

TextureHandle StyleResourceParser::parseTexture(const StyleMap& styleMap) const {
    return TextureParser(StyleValueReader(styleMap)).parse();
}

glm::vec4 StyleResourceParser::parseColor(const StyleMap& styleMap) const {
    return MaterialParser(StyleValueReader(styleMap)).parseColor();
}

glm::vec3 StyleResourceParser::parseScale(const StyleMap& styleMap) const {
    return ScaleParser(StyleValueReader(styleMap)).parse();
}

AnimationParseResult StyleResourceParser::parseAnimation(const StyleMap& styleMap) const {
    return AnimationParser(StyleValueReader(styleMap)).parse(styleMap);
}

bool StyleResourceParser::parseUseTexture(const StyleMap& styleMap) const {
    StyleValueReader reader(styleMap);
    return reader.readBool("useTexture").value_or(false);
}

std::string StyleResourceParser::parseGroup(const StyleMap& styleMap) const {
    StyleValueReader reader(styleMap);
    return reader.readString("group").value_or("");
}

std::optional<ecs::BehaviorComponent> StyleResourceParser::parseBehavior(const StyleMap& styleMap) const {
    return BehaviorParser(StyleValueReader(styleMap)).parse();
}