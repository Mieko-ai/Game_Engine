#include "resources/Parsers.h"
#include "TexturLibary/TextureManager.h"
#include "ShaderLibary/ShaderLibary.h"
#include "magic_enum.hpp"
#include <algorithm>
#include <iostream>
#include <sstream>
#include <stdexcept>

// ─────────────────────────────────────────────────────────────────────────────
//  TransformParser
// ─────────────────────────────────────────────────────────────────────────────

TransformParser::TransformParser(StyleValueReader reader)
    : m_reader(std::move(reader)) {}

glm::vec3 TransformParser::parseScale() const {
    glm::vec3 scale(1.0f);
    if (auto uniform = m_reader.readNumeric("scale"))   scale = glm::vec3(*uniform);
    if (auto x = m_reader.readNumeric("scale.x")) scale.x = *x;
    if (auto y = m_reader.readNumeric("scale.y")) scale.y = *y;
    if (auto z = m_reader.readNumeric("scale.z")) scale.z = *z;
    return scale;
}

// ─────────────────────────────────────────────────────────────────────────────
//  PhysicsResourceParser
// ─────────────────────────────────────────────────────────────────────────────

PhysicsResourceParser::PhysicsResourceParser(StyleValueReader reader)
    : m_reader(std::move(reader)) {}

std::optional<ecs::Rigidbody> PhysicsResourceParser::parse() const {
    const bool hasAny = m_reader.exists("rigidbody.static") ||
                        m_reader.exists("rigidbody.mass") ||
                        m_reader.exists("rigidbody.useGravity") ||
                        m_reader.exists("rigidbody.linearDamping");
    if (!hasAny) return std::nullopt;

    ecs::Rigidbody res;
    const bool isStatic = m_reader.readBool("rigidbody.static").value_or(false);
    if (auto v = m_reader.readNumeric("rigidbody.mass"))          res.mass          = *v;
    if (auto v = m_reader.readBool   ("rigidbody.useGravity"))    res.useGravity    = *v;
    if (auto v = m_reader.readNumeric("rigidbody.linearDamping")) res.linearDamping = *v;

    if (isStatic) {
        res.setMass(0.0f);        // invMass = 0 ⇒ unbeweglich
        res.useGravity = false;
    } else {
        res.setMass(res.mass);    // invMass aus mass ableiten (sonst 0 = fälschlich statisch)
    }
    return res;
}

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
//  BehaviorParser
// ─────────────────────────────────────────────────────────────────────────────

BehaviorParser::BehaviorParser(StyleValueReader reader) : m_reader(std::move(reader)) {}

std::optional<ecs::BehaviorComponent> BehaviorParser::parse() const {
    auto typeStr = m_reader.readString("behavior.type");
    if (!typeStr) return std::nullopt;

    ecs::BehaviorComponent comp;

    if (*typeStr == "Patrol") {
        ecs::PatrolBehavior patrol;
        if (auto v = m_reader.readNumeric("behavior.speed"))              patrol.speed                = *v;
        if (auto v = m_reader.readNumeric("behavior.waitTime"))           patrol.waitTime             = *v;
        if (auto v = m_reader.readBool   ("behavior.loop"))               patrol.loop                 = *v;
        if (auto v = m_reader.readString ("behavior.targetGroup"))        patrol.targetGroup          = *v;
        if (auto v = m_reader.readNumeric("behavior.reachAngle"))         patrol.reachAngle           = *v;
        if (auto v = m_reader.readNumeric("behavior.shootCooldown"))      patrol.shootCooldown        = *v;
        if (auto v = m_reader.readNumeric("behavior.projectileCount"))    patrol.shootProjectileCount = static_cast<int>(*v);
        if (auto v = m_reader.readNumeric("behavior.projectileSpeed"))    patrol.projectileSpeed      = *v;
        if (auto v = m_reader.readNumeric("behavior.projectileDistance")) patrol.projectileDistance   = *v;
        if (auto v = m_reader.readNumeric("behavior.projectileWaitTime")) patrol.projectileWaitTime   = *v;
        if (auto v = m_reader.readNumeric("behavior.preFireWaitTime"))    patrol.preFireWaitTime      = *v;
        if (auto v = m_reader.readNumeric("behavior.range"))              patrol.range                = *v;
        patrol.waypoints = parseWaypoints();
        comp.type = ecs::BehaviorType::Patrol;
        comp.data = patrol;
    } else if (*typeStr == "Interactable") {
        ecs::InteractableBehavior ia;
        if (auto v = m_reader.readNumeric("behavior.radius"))     ia.radius     = *v;
        if (auto v = m_reader.readString ("behavior.prompt"))     ia.prompt     = *v;
        if (auto v = m_reader.readString ("behavior.onInteract")) ia.onInteract = *v;
        comp.type = ecs::BehaviorType::Interactable;
        comp.data = ia;
    } else if (*typeStr == "EventListener") {
        ecs::EventListenerBehavior el;
        if (auto v = m_reader.readString("behavior.listenFor")) el.listenFor = *v;
        if (auto v = m_reader.readString("behavior.onReceive")) el.onReceive = *v;
        comp.type = ecs::BehaviorType::EventListener;
        comp.data = el;
    } else if (*typeStr == "Chase") {
        ecs::ChaseBehavior chase;
        if (auto v = m_reader.readNumeric("behavior.speed"))           chase.speed                = *v;
        if (auto v = m_reader.readNumeric("behavior.range"))           chase.range                = *v;
        if (auto v = m_reader.readNumeric("behavior.stopDistance"))    chase.stopDistance         = *v;
        if (auto v = m_reader.readNumeric("behavior.lerpSpeed"))       chase.lerpSpeed            = *v;
        if (auto v = m_reader.readString ("behavior.targetGroup"))     chase.targetGroup          = *v;
        if (auto v = m_reader.readNumeric("behavior.shootCooldown"))   chase.shootCooldown        = *v;
        if (auto v = m_reader.readNumeric("behavior.projectileCount")) chase.shootProjectileCount = static_cast<int>(*v);
        comp.type = ecs::BehaviorType::Chase;
        comp.data = chase;
    } else {
        return std::nullopt;
    }
    return comp;
}

std::vector<glm::vec2> BehaviorParser::parseWaypoints() const {
    std::vector<glm::vec2> waypoints;
    int count = static_cast<int>(m_reader.readNumeric("behavior.waypoints.count").value_or(0));
    for (int i = 0; i < count; ++i) {
        float x = m_reader.readNumeric("behavior.waypoints." + std::to_string(i) + ".x").value_or(0.0f);
        float y = m_reader.readNumeric("behavior.waypoints." + std::to_string(i) + ".y").value_or(0.0f);
        waypoints.push_back({x, y});
    }
    return waypoints;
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
