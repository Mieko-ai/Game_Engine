#include "resources/Parsers.h"
#include "Resources/TextureManager.h"
#include "Resources/ShaderLibary.h"
#include <iostream>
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
    ecs::Rigidbody res;
    bool found = false;

    if (auto v = m_reader.readBool("rigidbody.static"))          { res.Static(); found = true; }
    if (auto v = m_reader.readNumeric("rigidbody.mass"))         { res.mass          = *v; found = true; }
    if (auto v = m_reader.readBool("rigidbody.useGravity"))      { res.useGravity    = *v; found = true; }
    if (auto v = m_reader.readNumeric("rigidbody.linearDamping")){ res.linearDamping = *v; found = true; }

    return found ? std::optional<ecs::Rigidbody>(res) : std::nullopt;
}

// ─────────────────────────────────────────────────────────────────────────────
//  CollisionResourceParser
// ─────────────────────────────────────────────────────────────────────────────

CollisionResourceParser::CollisionResourceParser(StyleValueReader reader)
    : m_reader(std::move(reader)) {}

std::optional<ecs::CollisionBody> CollisionResourceParser::parse() const {
    auto layerStr = m_reader.readString("collision.layer");
    auto maskStr  = m_reader.readString("collision.mask");
    auto typeStr  = m_reader.readString("collision.type");
    if (!layerStr || !maskStr || !typeStr) return std::nullopt;

    ecs::CollisionBody res;
    res.layer        = EnumConverter::toCollisionLayer(*layerStr);
    res.mask         = EnumConverter::parseMask(*maskStr);
    res.colliderType = EnumConverter::toColliderType(*typeStr);
    res.boxes        = parseBoxes();
    res.spheres      = parseSpheres();
    return res;
}

std::vector<Box> CollisionResourceParser::parseBoxes() const {
    std::vector<Box> boxes;
    for (int i = 0; i < 16; i++) {
        const std::string prefix = "collision.box." + std::to_string(i) + ".";
        auto w = m_reader.readNumeric(prefix + "width");
        auto h = m_reader.readNumeric(prefix + "height");
        auto d = m_reader.readNumeric(prefix + "depth");
        if (!w && !h && !d) break;
        Box box;
        box.length = glm::vec3(w.value_or(0.f), h.value_or(0.f), d.value_or(0.f));
        if (auto ox = m_reader.readNumeric(prefix + "offset.x")) box.offset.x = *ox;
        if (auto oy = m_reader.readNumeric(prefix + "offset.y")) box.offset.y = *oy;
        if (auto oz = m_reader.readNumeric(prefix + "offset.z")) box.offset.z = *oz;
        boxes.push_back(box);
    }
    return boxes;
}

std::vector<Sphere> CollisionResourceParser::parseSpheres() const {
    std::vector<Sphere> spheres;
    for (int i = 0; i < 16; i++) {
        const std::string prefix = "collision.sphere." + std::to_string(i) + ".";
        auto radius = m_reader.readNumeric(prefix + "radius");
        if (!radius) break;
        Sphere sphere;
        sphere.radius = *radius;
        if (auto ox = m_reader.readNumeric(prefix + "offset.x")) sphere.offset.x = *ox;
        if (auto oy = m_reader.readNumeric(prefix + "offset.y")) sphere.offset.y = *oy;
        if (auto oz = m_reader.readNumeric(prefix + "offset.z")) sphere.offset.z = *oz;
        spheres.push_back(sphere);
    }
    return spheres;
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
