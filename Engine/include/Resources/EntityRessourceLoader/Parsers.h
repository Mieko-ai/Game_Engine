#pragma once
#include "ResourceData.h"
#include "Utility.h"
#include "Resources/TextureManager.h"

// ─────────────────────────────────────────────────────────────────────────────
//  Jeder Parser bekommt im Konstruktor einen StyleValueReader.
//  Kein Parser ruft einen anderen Parser direkt auf.
//  Alle geben reine Datenstrukturen zurück.
// ─────────────────────────────────────────────────────────────────────────────


// ─── Options-Seite ───────────────────────────────────────────────────────────

class TransformParser {
public:
    explicit TransformParser(const StyleValueReader& reader);

    // Liest "scale", "scale.x/y/z" und baut daraus einen vec3
    glm::vec3 parseScale() const;

private:
    const StyleValueReader& m_reader;
};


class PhysicsResourceParser {
public:
    explicit PhysicsResourceParser(const StyleValueReader& reader);

    // Gibt nullopt zurück wenn kein "rigidbody.*" Key vorhanden ist
    std::optional<ecs::Rigidbody> parse() const;

private:
    const StyleValueReader& m_reader;
};


class CollisionResourceParser {
public:
    explicit CollisionResourceParser(const StyleValueReader& reader);

    // Gibt nullopt zurück wenn "collision.layer/mask/type" fehlen
    std::optional<ecs::CollisionBody> parse() const;

private:
    std::vector<Box>    parseBoxes()    const;
    std::vector<Sphere> parseSpheres()  const;

    const StyleValueReader& m_reader;
};


// ─── Style-Seite ─────────────────────────────────────────────────────────────
class MeshParser {
public:
    explicit MeshParser(const StyleValueReader& reader);

    MeshHandle parse() const;

private:
    const StyleValueReader& m_reader;
};
class ShaderParser {
public:
    explicit ShaderParser(const StyleValueReader& reader);

    ShaderType parse() const;

private:
    const StyleValueReader& m_reader;
};


class TextureParser {
public:
    explicit TextureParser(const StyleValueReader& reader);

    // Wirft std::runtime_error wenn Parameter ungültig
    TextureHandle parse() const;

private:
    void validate(const TextureResource& tex) const;

    const StyleValueReader& m_reader;
};


class MaterialParser {
public:
    explicit MaterialParser(const StyleValueReader& reader);

    glm::vec4 parseColor() const;

private:
    const StyleValueReader& m_reader;
};


class ScaleParser {
public:
    explicit ScaleParser(const StyleValueReader& reader);

    // Liest "size" als Basiswert und überschreibt mit "scale.*"
    glm::vec3 parse() const;

private:
    const StyleValueReader& m_reader;
};


class AnimationParser {
public:
    explicit AnimationParser(const StyleValueReader& reader);

    ecs::AnimationSet parse(const StyleMap& styleMap) const;

private:
    struct TempClipData {
        bool hasStartFrame = false;
        bool hasFrameCount = false;
        bool hasFps        = false;
        int   startFrame   = 0;
        int   frameCount   = 0;
        float fps          = 10.0f;
    };

    void collectKeys(const StyleMap& styleMap,
                     std::unordered_map<std::string, TempClipData>& out) const;

    ecs::AnimationClip buildClip(const TempClipData& data) const;
    bool                  isValidClip(const TempClipData& data) const;

    const StyleValueReader& m_reader;
};


// ─────────────────────────────────────────────────────────────────────────────
//  Scene-Parser  –  NEU
//  Für .scene Dateien
// ─────────────────────────────────────────────────────────────────────────────

class SceneParser {
public:
    explicit SceneParser(const StyleValueReader& reader);

    // Liest "scene.name"
    std::string parseSceneName() const;

    // Liest "scene.gravity.x/y/z"
    glm::vec3 parseGravity() const;

private:
    const StyleValueReader& m_reader;
};


class SceneEntitiesParser {
public:
    explicit SceneEntitiesParser(const StyleMap& styleMap);

    // Parsiert alle [entity] Blöcke aus der .scene Datei
    // Gibt vector mit EntityDescription zurück
    std::vector<EntityDescription> parse() const;

private:
    struct EntityBlock {
        std::string name;
        StyleMap properties;
    };

    std::vector<EntityBlock> extractEntityBlocks() const;
    EntityDescription buildEntityFromBlock(const EntityBlock& block) const;

    const StyleMap& m_styleMap;
};