#pragma once
#include "ResourceData.h"
#include "Utility.h"
#include "Resources/TextureManager.h"

// ─────────────────────────────────────────────────────────────────────────────
//  Jeder Parser besitzt seinen StyleValueReader by value.
//  Kein dangling reference möglich.
// ─────────────────────────────────────────────────────────────────────────────


// ─── Options-Seite ───────────────────────────────────────────────────────────

class TransformParser {
public:
    explicit TransformParser(StyleValueReader reader);
    glm::vec3 parseScale() const;

private:
    StyleValueReader m_reader;
};


class PhysicsResourceParser {
public:
    explicit PhysicsResourceParser(StyleValueReader reader);
    std::optional<ecs::Rigidbody> parse() const;

private:
    StyleValueReader m_reader;
};


class CollisionResourceParser {
public:
    explicit CollisionResourceParser(StyleValueReader reader);
    std::optional<ecs::CollisionBody> parse() const;

private:
    std::vector<Box>    parseBoxes()   const;
    std::vector<Sphere> parseSpheres() const;

    StyleValueReader m_reader;
};


// ─── Style-Seite ─────────────────────────────────────────────────────────────

class MeshParser {
public:
    explicit MeshParser(StyleValueReader reader);
    MeshHandle parse() const;

private:
    StyleValueReader m_reader;
};


class ShaderParser {
public:
    explicit ShaderParser(StyleValueReader reader);
    ShaderType parse() const;

private:
    StyleValueReader m_reader;
};


class TextureParser {
public:
    explicit TextureParser(StyleValueReader reader);
    TextureHandle parse() const;

private:
    void validate(const TextureResource& tex) const;
    StyleValueReader m_reader;
};


class MaterialParser {
public:
    explicit MaterialParser(StyleValueReader reader);
    glm::vec4 parseColor() const;

private:
    StyleValueReader m_reader;
};


class ScaleParser {
public:
    explicit ScaleParser(StyleValueReader reader);
    glm::vec3 parse() const;

private:
    StyleValueReader m_reader;
};


struct AnimationParseResult {
    ecs::AnimationSet animationSet;
    std::unordered_map<std::string, std::string> soundPaths; // clip name → Dateipfad
};

class AnimationParser {
public:
    explicit AnimationParser(StyleValueReader reader);
    AnimationParseResult parse(const StyleMap& styleMap) const;

private:
    struct TempClipData {
        bool  hasStartFrame = false;
        bool  hasFrameCount = false;
        bool  hasFps        = false;
        int   startFrame    = 0;
        int   frameCount    = 0;
        float fps           = 10.0f;
        std::string soundPath;
        bool  hasSoundPath    = false;
        bool  isOneShot       = false;
        bool  isInterruptible = false;
    };

    void               collectKeys(const StyleMap& styleMap,
                                   std::unordered_map<std::string, TempClipData>& out) const;
    ecs::AnimationClip buildClip   (const TempClipData& data) const;
    bool               isValidClip (const TempClipData& data) const;

    StyleValueReader m_reader;
};


class BehaviorParser {
public:
    explicit BehaviorParser(StyleValueReader reader);
    std::optional<ecs::BehaviorComponent> parse() const;

private:
    std::vector<glm::vec2> parseWaypoints() const;

    StyleValueReader m_reader;
};


// ─── Scene-Seite ─────────────────────────────────────────────────────────────

class SceneParser {
public:
    explicit SceneParser(StyleValueReader reader);

    std::string parseSceneName() const;
    glm::vec3   parseGravity()   const;

private:
    StyleValueReader m_reader;
};


class SceneEntitiesParser {
public:
    explicit SceneEntitiesParser(StyleMap styleMap);

    std::vector<EntityDescription> parse() const;

private:
    EntityDescription buildEntity(const std::string& entityName) const;

    StyleMap m_styleMap;
};