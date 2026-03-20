#include "Parsers.h"
#include "Resources/TextureManager.h"
#include <iostream>
#include <stdexcept>

#include "Resources/ShaderLibary.h"

// ─────────────────────────────────────────────────────────────────────────────
//  TransformParser
// ─────────────────────────────────────────────────────────────────────────────

TransformParser::TransformParser(const StyleValueReader& reader)
    : m_reader(reader) {}

glm::vec3 TransformParser::parseScale() const {
    glm::vec3 scale(1.0f);
    bool found = false;

    // Uniformer Scale überschreibt den Standardwert
    if (auto uniform = m_reader.readNumeric("scale")) {
        scale = glm::vec3(*uniform);
        found = true;
    }

    // Einzelne Achsen überschreiben den uniformen Wert
    if (auto x = m_reader.readNumeric("scale.x")) { scale.x = *x; found = true; }
    if (auto y = m_reader.readNumeric("scale.y")) { scale.y = *y; found = true; }
    if (auto z = m_reader.readNumeric("scale.z")) { scale.z = *z; found = true; }

    return scale;
}

// ─────────────────────────────────────────────────────────────────────────────
//  PhysicsResourceParser
// ─────────────────────────────────────────────────────────────────────────────

PhysicsResourceParser::PhysicsResourceParser(const StyleValueReader& reader)
    : m_reader(reader) {}

std::optional<ecs::Rigidbody> PhysicsResourceParser::parse() const {
    ecs::Rigidbody res;
    bool found = false;

    if (auto gravity = m_reader.readBool("rigidbody.static")) {
        res.Static();
        found = true;
    }
    if (auto mass = m_reader.readNumeric("rigidbody.mass")) {
        res.mass = *mass;
        found = true;
    }
    if (auto gravity = m_reader.readBool("rigidbody.useGravity")) {
        res.useGravity = *gravity;
        found = true;
    }
    if (auto damping = m_reader.readNumeric("rigidbody.linearDamping")) {
        res.linearDamping = *damping;
        found = true;
    }

    return found ? std::optional<ecs::Rigidbody>(res) : std::nullopt;
}

// ─────────────────────────────────────────────────────────────────────────────
//  CollisionResourceParser
// ─────────────────────────────────────────────────────────────────────────────

CollisionResourceParser::CollisionResourceParser(const StyleValueReader& reader)
    : m_reader(reader) {}

std::optional<ecs::CollisionBody> CollisionResourceParser::parse() const {
    auto layerStr = m_reader.readString("collision.layer");
    auto maskStr  = m_reader.readString("collision.mask");
    auto typeStr  = m_reader.readString("collision.type");

    // Alle drei Pflichtfelder müssen vorhanden sein
    if (!layerStr || !maskStr || !typeStr) return std::nullopt;

    ecs::CollisionBody res;
    res.layer           = EnumConverter::toCollisionLayer(*layerStr);
    res.mask            = EnumConverter::parseMask(*maskStr);
    res.colliderType    = EnumConverter::toColliderType(*typeStr);
    res.boxes           = parseBoxes();
    res.spheres         = parseSpheres();

    return res;
}

std::vector<Box> CollisionResourceParser::parseBoxes() const {
    std::vector<Box> boxes;

    for (int i = 0; i < 16; i++) {
        const std::string prefix = "collision.box." + std::to_string(i) + ".";

        auto w = m_reader.readNumeric(prefix + "width");
        auto h = m_reader.readNumeric(prefix + "height");
        auto d = m_reader.readNumeric(prefix + "depth");

        // Kein einziger Wert → keine weiteren Boxen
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
//  ShaderParser
// ─────────────────────────────────────────────────────────────────────────────

MeshParser::MeshParser(const StyleValueReader &reader) : m_reader(reader) {
}

MeshHandle MeshParser::parse() const {

    if (auto s = m_reader.readString("mesh")) {
        return MeshLibrary::requestMesh(*s);
    }
    return -1;
}

ShaderParser::ShaderParser(const StyleValueReader& reader)
    : m_reader(reader) {}

ShaderType ShaderParser::parse() const {
    if (auto s = m_reader.readString("shader")) {
        return EnumConverter::toShaderType(*s);
    }
    return ShaderType::NONE;
}

// ─────────────────────────────────────────────────────────────────────────────
//  TextureParser
// ─────────────────────────────────────────────────────────────────────────────

TextureParser::TextureParser(const StyleValueReader& reader)
    : m_reader(reader) {}

TextureHandle TextureParser::parse() const {
    TextureHandle handle;

    TextureResource tex;
    if (auto path = m_reader.readString("texturePath"))       tex.path       = *path;
    if (auto h    = m_reader.readInt   ("textureHeight"))     tex.height     = *h;
    if (auto w    = m_reader.readInt   ("textureWidth"))      tex.width      = *w;
    if (auto fc   = m_reader.readInt   ("textureFrameCount")) tex.frameCount = *fc;

    validate(tex);

    // TextureParser ist der einzige Ort, der TextureManager kennt
    handle = TextureManager::enqueueLoadRequest(tex.path, tex.width, tex.height, tex.frameCount);
    return handle;
}

void TextureParser::validate(const TextureResource& tex) const {
    if (tex.path.empty() || tex.width <= 0 || tex.height <= 0 || tex.frameCount <= 0) {
        std::cerr << "Fehler: Ungültige Texturparameter! "
                  << "(Pfad='" << tex.path       << "', "
                  << "Breite=" << tex.width      << ", "
                  << "Höhe="   << tex.height     << ", "
                  << "Frames=" << tex.frameCount << ")\n";
        throw std::runtime_error("Ungültige Texturparameter übergeben.");
    }
}

// ─────────────────────────────────────────────────────────────────────────────
//  MaterialParser
// ─────────────────────────────────────────────────────────────────────────────

MaterialParser::MaterialParser(const StyleValueReader& reader)
    : m_reader(reader) {}

glm::vec4 MaterialParser::parseColor() const {
    if (auto color = m_reader.readColor("color")) {
        return *color;
    }
    return glm::vec4(1.0f); // Default: weiß
}

// ─────────────────────────────────────────────────────────────────────────────
//  ScaleParser
// ─────────────────────────────────────────────────────────────────────────────

ScaleParser::ScaleParser(const StyleValueReader& reader)
    : m_reader(reader) {}

glm::vec3 ScaleParser::parse() const {
    // Basiswert aus "size"
    float baseSize = 1.0f;
    if (auto sizeF = m_reader.readNumeric("size")) {
        baseSize = *sizeF;
    }

    glm::vec3 scale(baseSize);

    // Achsen-Overrides aus "scale.*"
    if (auto uniform = m_reader.readNumeric("scale"))   scale = glm::vec3(*uniform);
    if (auto x       = m_reader.readNumeric("scale.x")) scale.x = *x;
    if (auto y       = m_reader.readNumeric("scale.y")) scale.y = *y;
    if (auto z       = m_reader.readNumeric("scale.z")) scale.z = *z;

    return scale;
}

// ─────────────────────────────────────────────────────────────────────────────
//  AnimationParser
// ─────────────────────────────────────────────────────────────────────────────

AnimationParser::AnimationParser(const StyleValueReader& reader)
    : m_reader(reader) {}

ecs::AnimationSet AnimationParser::parse(const StyleMap& styleMap) const {
    std::unordered_map<std::string, TempClipData> tempClips;
    collectKeys(styleMap, tempClips);

    ecs::AnimationSet result;


    for (const auto& [clipName, data] : tempClips) {
        if (!isValidClip(data)) continue;

        result.clips[clipName] = buildClip(data);

        if (result.defaultClipName.empty()) {
            result.defaultClipName = clipName;
        }
    }
    result.currentClipName = result.defaultClipName;
    return result;
}

void AnimationParser::collectKeys(const StyleMap& styleMap,
                                   std::unordered_map<std::string, TempClipData>& out) const {
    for (const auto& [fullKey, _] : styleMap) {
        std::string clipName, property;
        if (!KeyParser::extractAnimationKeyParts(fullKey, clipName, property)) continue;
        if (clipName.empty()) continue;

        TempClipData& clip = out[clipName];

        if (property == "startFrame") {
            if (auto v = m_reader.readInt(fullKey)) { clip.startFrame = *v; clip.hasStartFrame = true; }
        } else if (property == "frameCount") {
            if (auto v = m_reader.readInt(fullKey)) { clip.frameCount = *v; clip.hasFrameCount = true; }
        } else if (property == "fps") {
            if (auto v = m_reader.readInt(fullKey)) { clip.fps = static_cast<float>(*v); clip.hasFps = true; }
        }
        // Unbekannte Properties werden ignoriert
    }
}

bool AnimationParser::isValidClip(const TempClipData& data) const {
    return data.hasStartFrame && data.hasFrameCount && data.hasFps && data.frameCount > 0;
}

ecs::AnimationClip AnimationParser::buildClip(const TempClipData& data) const {
    ecs::AnimationClip clip;
    clip.startFrameIndex = data.startFrame;
    clip.frameCount      = data.frameCount;
    clip.framesPerSecond = data.fps;
    return clip;
}


// ─────────────────────────────────────────────────────────────────────────────
//  SceneParser  –  NEU
// ─────────────────────────────────────────────────────────────────────────────

SceneParser::SceneParser(const StyleValueReader& reader)
    : m_reader(reader) {}

std::string SceneParser::parseSceneName() const {
    if (auto name = m_reader.readString("scene.name")) {
        return *name;
    }
    return "Unnamed Scene";
}

glm::vec3 SceneParser::parseGravity() const {
    glm::vec3 gravity(0.0f, -9.8f, 0.0f); // Default: Erde-ähnlich

    if (auto x = m_reader.readNumeric("scene.gravity.x")) gravity.x = *x;
    if (auto y = m_reader.readNumeric("scene.gravity.y")) gravity.y = *y;
    if (auto z = m_reader.readNumeric("scene.gravity.z")) gravity.z = *z;

    return gravity;
}


// ─────────────────────────────────────────────────────────────────────────────
//  SceneEntitiesParser  –  NEU
// ─────────────────────────────────────────────────────────────────────────────
SceneEntitiesParser::SceneEntitiesParser(const StyleMap& styleMap)
    : m_styleMap(styleMap) {}

std::vector<EntityDescription> SceneEntitiesParser::parse() const {
    auto blocks = extractEntityBlocks();
    std::vector<EntityDescription> result;
    result.reserve(blocks.size());
    for (const auto& block : blocks)
        result.push_back(buildEntityFromBlock(block));
    return result;
}

std::vector<SceneEntitiesParser::EntityBlock> SceneEntitiesParser::extractEntityBlocks() const {
    // Sammle alle Entity-Properties gruppiert nach Prefix
    std::unordered_map<std::string, StyleMap> entityMaps;
    std::vector<std::string> order; // Reihenfolge merken

    for (const auto& [key, value] : m_styleMap) {
        if (key.rfind("scene.", 0) == 0 || key == "name") continue;

        size_t dotPos = key.find('.');
        if (dotPos == std::string::npos) continue;

        std::string entityName = key.substr(0, dotPos);
        std::string property   = key.substr(dotPos + 1);

        if (entityMaps.find(entityName) == entityMaps.end())
            order.push_back(entityName);

        entityMaps[entityName][property] = value;
    }

    std::vector<EntityBlock> blocks;
    blocks.reserve(order.size());
    for (const auto& name : order)
        blocks.push_back({ name, entityMaps.at(name) });
    return blocks;
}

EntityDescription SceneEntitiesParser::buildEntityFromBlock(const EntityBlock& block) const {
    StyleValueReader reader(block.properties);
    EntityDescription entity;

    entity.entityName  = block.name;
    entity.optionFile  = reader.readString("option").value_or("");
    entity.position.x  = reader.readNumeric("position.x").value_or(0.0f);
    entity.position.y  = reader.readNumeric("position.y").value_or(0.0f);
    entity.position.z  = reader.readNumeric("position.z").value_or(0.0f);
    entity.rotation.x  = reader.readNumeric("rotation.x").value_or(0.0f);
    entity.rotation.y  = reader.readNumeric("rotation.y").value_or(0.0f);
    entity.rotation.z  = reader.readNumeric("rotation.z").value_or(0.0f);
    entity.scale.x     = reader.readNumeric("scale.x").value_or(1.0f);
    entity.scale.y     = reader.readNumeric("scale.y").value_or(1.0f);
    entity.scale.z     = reader.readNumeric("scale.z").value_or(1.0f);

    return entity;
}