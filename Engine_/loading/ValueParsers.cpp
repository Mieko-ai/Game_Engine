#include "loading/ValueParsers.h"
#include "resources/TexturLibary/TextureManager.h"
#include "resources/ShaderLibary/ShaderLibary.h"
#include "magic_enum.hpp"
#include <algorithm>
#include <iostream>
#include <sstream>
#include <stdexcept>

// ─────────────────────────────────────────────────────────────────────────────
//  CollisionResourceParser
// ─────────────────────────────────────────────────────────────────────────────

CollisionResourceParser::CollisionResourceParser(StyleValueReader reader)
    : m_reader(std::move(reader)) {}

std::vector<ParsedCollider> CollisionResourceParser::parse() const {
    std::vector<ParsedCollider> colliders;
    for (int i = 0; i < 16; ++i) {
        ParsedCollider pc;
        if (!parseOne(i, pc)) break;
        colliders.push_back(std::move(pc));
    }
    return colliders;
}

bool CollisionResourceParser::parseOne(int index, ParsedCollider& out) const {
    // Schema: collision.collider.<i>.{types,layer,mask,box.{width,height,depth,offset.*}}
    const std::string p = "collision.collider." + std::to_string(index) + ".";

    auto w = m_reader.readNumeric(p + "box.width");
    auto h = m_reader.readNumeric(p + "box.height");
    auto d = m_reader.readNumeric(p + "box.depth");
    // Kein Box-Maß ⇒ dieser Collider existiert nicht (Ende der Liste).
    if (!w && !h && !d) return false;

    out.size   = glm::vec3(w.value_or(1.0f), h.value_or(1.0f), d.value_or(1.0f));
    out.offset = glm::vec3(m_reader.readNumeric(p + "box.offset.x").value_or(0.0f),
                           m_reader.readNumeric(p + "box.offset.y").value_or(0.0f),
                           m_reader.readNumeric(p + "box.offset.z").value_or(0.0f));

    out.layer = m_reader.readString(p + "layer")
                    ? EnumConverter::toCollisionLayer(*m_reader.readString(p + "layer"))
                    : LAYER_ENTITY;
    out.mask  = static_cast<CollisionLayers>(
        m_reader.readString(p + "mask") ? EnumConverter::parseMask(*m_reader.readString(p + "mask")) : 0u);

    // Typ-Liste: "Hitbox|Solid" (vom JSON-Flattener gejoint). Default Solid.
    out.types.clear();
    if (auto typesStr = m_reader.readString(p + "types")) {
        std::stringstream ss(*typesStr);
        std::string token;
        while (std::getline(ss, token, '|')) {
            token.erase(std::remove_if(token.begin(), token.end(), ::isspace), token.end());
            if (token.empty()) continue;
            if (auto tag = magic_enum::enum_cast<CollTypeTag>(token))
                out.types.push_back(*tag);
        }
    }
    if (out.types.empty()) out.types.push_back(CollTypeTag::Solid);
    return true;
}

// ─────────────────────────────────────────────────────────────────────────────
//  MeshParser
// ─────────────────────────────────────────────────────────────────────────────

MeshParser::MeshParser(StyleValueReader reader) : m_reader(std::move(reader)) {}

MeshHandle MeshParser::parse() const {
    if (auto s = m_reader.readString("mesh")) {
        if (*s == "undefined" || s->empty()) return -1;
        return MeshLibrary::requestMesh(*s);
    }
    return -1;
}

ModelParser::ModelParser(StyleValueReader reader) : m_reader(std::move(reader)) {}

ModelHandle ModelParser::parse() const {
    const auto path = m_reader.readString("model");
    if (!path || path->empty()) return kInvalidModel;
    return ModelLibrary::requestModel(*path);
}

SkeletalAnimationParser::SkeletalAnimationParser(StyleValueReader reader)
    : m_reader(std::move(reader)) {}

ecs::SkeletalAnimationComponent SkeletalAnimationParser::parse() const {
    ecs::SkeletalAnimationComponent animation;
    animation.clip = m_reader.readString("skeletalAnimation.clip").value_or("");
    animation.playbackSpeed = m_reader.readNumeric("skeletalAnimation.speed").value_or(1.0f);
    animation.loop = m_reader.readBool("skeletalAnimation.loop").value_or(true);
    animation.fadeSeconds = m_reader.readNumeric("skeletalAnimation.fade").value_or(0.18f);
    animation.state = m_reader.readString("skeletalAnimation.default").value_or("");
    return animation;
}

ecs::SkeletalClipLibrary SkeletalAnimationParser::parseLibrary(const StyleMap& styleMap) const {
    ecs::SkeletalClipLibrary library;
    library.defaultState = m_reader.readString("skeletalAnimation.default").value_or("");

    // Zustandsnamen aus den Keys ziehen: "skeletalAnimation.clips.<state>.<feld>".
    // Der Zustandsname darf keinen Punkt enthalten, sonst waere er nicht
    // eindeutig vom Feldnamen zu trennen.
    static const std::string prefix = "skeletalAnimation.clips.";
    for (const auto& [key, value] : styleMap) {
        if (!KeyParser::startsWith(key, prefix)) continue;
        const std::string rest = key.substr(prefix.size());
        std::string stateName, property;
        if (!KeyParser::splitOnce(rest, '.', stateName, property)) continue;
        if (stateName.empty() || property.find('.') != std::string::npos) continue;
        library.clips.emplace(stateName, ecs::SkeletalClipDef{});
    }

    for (auto& [stateName, def] : library.clips) {
        const std::string base = prefix + stateName + ".";
        def.clip        = m_reader.readString (base + "clip").value_or("");
        def.speed       = m_reader.readNumeric(base + "speed").value_or(1.0f);
        def.loop        = m_reader.readBool   (base + "loop").value_or(true);
        def.fadeSeconds = std::max(0.0f, m_reader.readNumeric(base + "fade").value_or(0.18f));
        def.groundSpeed = std::max(0.0f, m_reader.readNumeric(base + "groundSpeed").value_or(0.0f));
        def.syncPhase   = m_reader.readBool   (base + "syncPhase").value_or(false);
        def.role        = m_reader.readString (base + "role").value_or("");
    }

    if (library.defaultState.empty() && !library.clips.empty())
        library.defaultState = library.clips.begin()->first;

    return library;
}

// ─────────────────────────────────────────────────────────────────────────────
//  FootIkParser
// ─────────────────────────────────────────────────────────────────────────────

FootIkParser::FootIkParser(StyleValueReader reader)
    : m_reader(std::move(reader)) {}

std::optional<ecs::FootIk> FootIkParser::parse() const {
    // Ohne Hueftgelenk gibt es keinen foot_ik-Abschnitt im Blatt.
    auto hip = m_reader.readString("footIk.hip");
    if (!hip || hip->empty()) return std::nullopt;

    ecs::FootIk ik;
    ik.hip = *hip;
    ik.enabled = m_reader.readBool("footIk.enabled").value_or(true);
    for (int leg = 0; leg < 2; ++leg) {
        const std::string base = "footIk.legs." + std::to_string(leg) + ".";
        ik.thigh[leg] = m_reader.readString(base + "thigh").value_or(ik.thigh[leg]);
        ik.calf[leg]  = m_reader.readString(base + "calf").value_or(ik.calf[leg]);
        ik.foot[leg]  = m_reader.readString(base + "foot").value_or(ik.foot[leg]);
    }
    ik.probeUp    = std::max(0.05f, m_reader.readNumeric("footIk.probeUp").value_or(ik.probeUp));
    ik.maxDrop    = std::max(0.0f,  m_reader.readNumeric("footIk.maxDrop").value_or(ik.maxDrop));
    ik.maxRise    = std::max(0.0f,  m_reader.readNumeric("footIk.maxRise").value_or(ik.maxRise));
    ik.footOffset = m_reader.readNumeric("footIk.footOffset").value_or(ik.footOffset);
    ik.maxKneeBendDeg =
        glm::clamp(m_reader.readNumeric("footIk.maxKneeBendDeg").value_or(ik.maxKneeBendDeg),
                   5.0f, 170.0f);
    ik.maxFootRollDeg =
        glm::clamp(m_reader.readNumeric("footIk.maxFootRollDeg").value_or(ik.maxFootRollDeg),
                   0.0f, 80.0f);
    ik.blendSeconds = std::max(0.0f, m_reader.readNumeric("footIk.blendSeconds").value_or(ik.blendSeconds));
    ik.weight = glm::clamp(m_reader.readNumeric("footIk.weight").value_or(ik.weight), 0.0f, 1.0f);
    return ik;
}

// ─────────────────────────────────────────────────────────────────────────────
//  AnimationLayersParser
// ─────────────────────────────────────────────────────────────────────────────

AnimationLayersParser::AnimationLayersParser(StyleValueReader reader)
    : m_reader(std::move(reader)) {}

ecs::AnimationLayers AnimationLayersParser::parse(const StyleMap& styleMap) const {
    ecs::AnimationLayers result;

    // ── Masken ──────────────────────────────────────────────────────────────
    // Keys: animationMasks.<name>.roots.<i> | .children | .falloff
    static const std::string maskPrefix = "animationMasks.";
    std::vector<std::string> maskNames;
    for (const auto& [key, value] : styleMap) {
        if (!KeyParser::startsWith(key, maskPrefix)) continue;
        std::string maskName, property;
        if (!KeyParser::splitOnce(key.substr(maskPrefix.size()), '.', maskName, property))
            continue;
        if (maskName.empty()) continue;
        if (std::find(maskNames.begin(), maskNames.end(), maskName) == maskNames.end())
            maskNames.push_back(maskName);
    }

    for (const std::string& maskName : maskNames) {
        ecs::AnimationMask mask;
        mask.name = maskName;
        const std::string base = maskPrefix + maskName + ".";
        // Wurzeln sind luckenlos von 0 an durchnummeriert (so flacht der
        // AssetLoader das Array); beim ersten Loch ist Schluss.
        for (int i = 0; i < 32; ++i) {
            auto root = m_reader.readString(base + "roots." + std::to_string(i));
            if (!root || root->empty()) break;
            mask.roots.push_back(*root);
        }
        mask.includeChildren = m_reader.readBool(base + "children").value_or(true);
        mask.falloff = std::max(0.0f, m_reader.readNumeric(base + "falloff").value_or(0.0f));
        if (mask.roots.empty()) {
            std::cerr << "[AnimationLayersParser] Maske '" << maskName
                      << "' hat keine roots und bleibt unbenutzt.\n";
            continue;
        }
        result.masks.push_back(std::move(mask));
    }

    // ── Layer ───────────────────────────────────────────────────────────────
    // Keys: animationLayers.<i>.<feld>; die Reihenfolge der Indizes ist die
    // Mischreihenfolge, deshalb hier strikt von 0 an aufsteigend lesen.
    for (int i = 0; i < 32; ++i) {
        const std::string base = "animationLayers." + std::to_string(i) + ".";
        auto name = m_reader.readString(base + "name");
        if (!name || name->empty()) break;

        ecs::AnimationLayer layer;
        layer.name = *name;
        layer.clip = m_reader.readString(base + "clip").value_or("");
        layer.reference = m_reader.readString(base + "reference").value_or("");
        layer.mask = m_reader.readString(base + "mask").value_or("");
        const std::string blend = m_reader.readString(base + "blend").value_or("override");
        layer.mode = blend == "additive" ? ecs::AnimationBlendMode::Additive
                                         : ecs::AnimationBlendMode::Override;
        layer.targetWeight = glm::clamp(
            m_reader.readNumeric(base + "weight").value_or(0.0f), 0.0f, 1.0f);
        // Startgewicht = Zielgewicht: ein Layer, der im Blatt mit Gewicht
        // angelegt ist, soll sofort wirken und nicht erst einblenden.
        layer.weight = layer.targetWeight;
        layer.fadeSeconds = std::max(0.0f, m_reader.readNumeric(base + "fade").value_or(0.15f));
        layer.speed = m_reader.readNumeric(base + "speed").value_or(1.0f);
        layer.loop = m_reader.readBool(base + "loop").value_or(true);
        // Ohne Maskenangabe gilt der Layer fuer den ganzen Koerper.
        layer.maskIndex = layer.mask.empty() ? -1 : -2;
        result.layers.push_back(std::move(layer));
    }

    return result;
}

// ─────────────────────────────────────────────────────────────────────────────
//  ShaderParser
// ─────────────────────────────────────────────────────────────────────────────

ShaderParser::ShaderParser(StyleValueReader reader) : m_reader(std::move(reader)) {}

ShaderType ShaderParser::parse() const {
    if (auto s = m_reader.readString("shader"))
        return EnumConverter::toShaderType(*s);
    return ShaderType::NONE;
}

// ─────────────────────────────────────────────────────────────────────────────
//  TextureParser
// ─────────────────────────────────────────────────────────────────────────────

TextureParser::TextureParser(StyleValueReader reader) : m_reader(std::move(reader)) {}

TextureHandle TextureParser::parse() const {
    auto path = m_reader.readString("texturePath");
    if (!path || path->empty()) return 0;
    TextureResource tex;
    tex.path = *path;
    if (auto h  = m_reader.readInt("textureHeight"))     tex.height     = *h;
    if (auto w  = m_reader.readInt("textureWidth"))      tex.width      = *w;
    if (auto fc = m_reader.readInt("textureFrameCount")) tex.frameCount = *fc;
    validate(tex);
    return TextureManager::enqueueLoadRequest(tex.path, tex.width, tex.height, tex.frameCount);
}

std::optional<ecs::MultiTextureComponent> TextureParser::parseMulti() const {
    auto path0 = m_reader.readString("textures.0.path");
    if (!path0 || path0->empty()) return std::nullopt;

    ecs::MultiTextureComponent mt{};
    for (int i = 0; i < 32; i++) {
        const std::string pfx = "textures." + std::to_string(i) + ".";
        auto path = m_reader.readString(pfx + "path");
        if (!path || path->empty()) break;
        const int w  = m_reader.readInt(pfx + "width").value_or(0);
        const int h  = m_reader.readInt(pfx + "height").value_or(0);
        const int fc = m_reader.readInt(pfx + "frameCount").value_or(1);
        mt.handles[i]    = TextureManager::enqueueLoadRequest(*path, w, h, fc);
        mt.baseLayers[i] = 0;
        mt.count++;
    }
    return mt.count > 0 ? std::optional<ecs::MultiTextureComponent>(mt) : std::nullopt;
}

void TextureParser::validate(const TextureResource& tex) const {
    if (tex.path.empty() || tex.width <= 0 || tex.height <= 0 || tex.frameCount <= 0) {
        std::cerr << "Fehler: Ungültige Texturparameter! "
                  << "(Pfad='" << tex.path << "', "
                  << "Breite=" << tex.width << ", "
                  << "Höhe=" << tex.height << ", "
                  << "Frames=" << tex.frameCount << ")\n";
        throw std::runtime_error("Ungültige Texturparameter übergeben.");
    }
}

// ─────────────────────────────────────────────────────────────────────────────
//  MaterialParser
// ─────────────────────────────────────────────────────────────────────────────

MaterialParser::MaterialParser(StyleValueReader reader) : m_reader(std::move(reader)) {}

glm::vec4 MaterialParser::parseColor() const {
    if (auto color = m_reader.readColor("color")) return *color;
    return glm::vec4(1.0f);
}

// ─────────────────────────────────────────────────────────────────────────────
//  ScaleParser
// ─────────────────────────────────────────────────────────────────────────────

ScaleParser::ScaleParser(StyleValueReader reader) : m_reader(std::move(reader)) {}

glm::vec3 ScaleParser::parse() const {
    float baseSize = m_reader.readNumeric("size").value_or(1.0f);
    glm::vec3 scale(baseSize);
    if (auto uniform = m_reader.readNumeric("scale"))   scale = glm::vec3(*uniform);
    if (auto x       = m_reader.readNumeric("scale.x")) scale.x = *x;
    if (auto y       = m_reader.readNumeric("scale.y")) scale.y = *y;
    if (auto z       = m_reader.readNumeric("scale.z")) scale.z = *z;
    return scale;
}

// ─────────────────────────────────────────────────────────────────────────────
//  AnimationParser
// ─────────────────────────────────────────────────────────────────────────────

AnimationParser::AnimationParser(StyleValueReader reader) : m_reader(std::move(reader)) {}

AnimationParseResult AnimationParser::parse(const StyleMap& styleMap) const {
    std::unordered_map<std::string, TempClipData> tempClips;
    collectKeys(styleMap, tempClips);

    AnimationParseResult result;
    auto& animSet = result.animationSet;

    for (const auto& [clipName, data] : tempClips) {
        if (!isValidClip(data)) continue;
        animSet.clips[clipName] = buildClip(data);
        if (data.hasSoundPath && !data.soundPath.empty())
            result.soundPaths[clipName] = data.soundPath;
    }

    if (auto def = m_reader.readString("animation.default")) {
        if (animSet.clips.count(*def))
            animSet.defaultClipName = *def;
    }
    if (animSet.defaultClipName.empty() && !animSet.clips.empty()) {
        if (animSet.clips.count("idle"))
            animSet.defaultClipName = "idle";
        else
            animSet.defaultClipName = animSet.clips.begin()->first;
    }
    animSet.currentClipName = animSet.defaultClipName;
    return result;
}

void AnimationParser::collectKeys(const StyleMap& styleMap,
                                   std::unordered_map<std::string, TempClipData>& out) const {
    for (const auto& [fullKey, _] : styleMap) {
        std::string clipName, property;
        if (!KeyParser::extractAnimationKeyParts(fullKey, clipName, property)) continue;
        if (clipName.empty()) continue;
        TempClipData& clip = out[clipName];
        if      (property == "startFrame")    { if (auto v = m_reader.readInt   (fullKey)) { clip.startFrame = *v;                 clip.hasStartFrame = true; } }
        else if (property == "frameCount")    { if (auto v = m_reader.readInt   (fullKey)) { clip.frameCount = *v;                 clip.hasFrameCount = true; } }
        else if (property == "fps")           { if (auto v = m_reader.readInt   (fullKey)) { clip.fps        = static_cast<float>(*v); clip.hasFps    = true; } }
        else if (property == "sound")         { if (auto v = m_reader.readString(fullKey)) { clip.soundPath  = *v;                 clip.hasSoundPath  = true; } }
        else if (property == "oneShot")       { if (auto v = m_reader.readBool  (fullKey)) { clip.isOneShot        = *v; } }
        else if (property == "interruptible") { if (auto v = m_reader.readBool  (fullKey)) { clip.isInterruptible  = *v; } }
    }
}

bool AnimationParser::isValidClip(const TempClipData& data) const {
    return data.hasStartFrame && data.hasFrameCount && data.hasFps && data.frameCount > 0;
}

ecs::AnimationClip AnimationParser::buildClip(const TempClipData& data) const {
    ecs::AnimationClip clip;
    clip.startFrameIndex  = data.startFrame;
    clip.frameCount       = data.frameCount;
    clip.framesPerSecond  = data.fps;
    clip.isOneShot        = data.isOneShot;
    clip.isInterruptible  = data.isInterruptible;
    return clip;
}

// ─────────────────────────────────────────────────────────────────────────────
//  SceneParser
// ─────────────────────────────────────────────────────────────────────────────

SceneParser::SceneParser(StyleValueReader reader) : m_reader(std::move(reader)) {}

std::string SceneParser::parseSceneName() const {
    return m_reader.readString("scene.name").value_or("Unnamed Scene");
}

glm::vec3 SceneParser::parseGravity() const {
    glm::vec3 gravity(0.0f, -9.8f, 0.0f);
    if (auto x = m_reader.readNumeric("scene.gravity.x")) gravity.x = *x;
    if (auto y = m_reader.readNumeric("scene.gravity.y")) gravity.y = *y;
    if (auto z = m_reader.readNumeric("scene.gravity.z")) gravity.z = *z;
    return gravity;
}

// ─────────────────────────────────────────────────────────────────────────────
//  SceneEntitiesParser
// ─────────────────────────────────────────────────────────────────────────────

SceneEntitiesParser::SceneEntitiesParser(StyleMap styleMap)
    : m_styleMap(std::move(styleMap)) {}

std::vector<EntityDescription> SceneEntitiesParser::parse() const {
    std::vector<EntityDescription> result;
    for (int i = 0; i < 256; i++) {
        const std::string key = "entity." + std::to_string(i);
        auto it = m_styleMap.find(key);
        if (it == m_styleMap.end()) break;
        const std::string& entityName = std::get<std::string>(it->second);
        if (entityName.empty()) continue;
        result.push_back(buildEntity(entityName));
    }
    return result;
}

EntityDescription SceneEntitiesParser::buildEntity(const std::string& name) const {
    StyleValueReader reader(m_styleMap);
    const std::string p = name + ".";
    EntityDescription entity;
    entity.entityName  = name;
    entity.optionFile  = reader.readString (p + "option"    ).value_or("");
    entity.position.x  = reader.readNumeric(p + "position.x").value_or(0.0f);
    entity.position.y  = reader.readNumeric(p + "position.y").value_or(0.0f);
    entity.position.z  = reader.readNumeric(p + "position.z").value_or(0.0f);
    entity.rotation.x  = reader.readNumeric(p + "rotation.x").value_or(0.0f);
    entity.rotation.y  = reader.readNumeric(p + "rotation.y").value_or(0.0f);
    entity.rotation.z  = reader.readNumeric(p + "rotation.z").value_or(0.0f);
    entity.scale.x     = reader.readNumeric(p + "scale.x"   ).value_or(1.0f);
    entity.scale.y     = reader.readNumeric(p + "scale.y"   ).value_or(1.0f);
    entity.scale.z     = reader.readNumeric(p + "scale.z"   ).value_or(1.0f);
    return entity;
}
