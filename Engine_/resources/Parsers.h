#pragma once
#include "resources/ResourceData.h"
#include "resources/Utility.h"
#include "Resources/TextureManager.h"
#include "Resources/MeshLibrary.h"

// ─────────────────────────────────────────────────────────────────────────────
//  Interne Lade-Datenstrukturen (Parser-Ausgabe, nicht öffentliche API).
//  EntityResources (LoadTypes.h) ist die öffentliche, einheitliche Struktur.
// ─────────────────────────────────────────────────────────────────────────────

struct StylesheetResourses {
    std::optional<MeshHandle>                    mesh_handle;
    std::optional<ShaderType>                    shaderID;
    glm::vec4                                    color         = glm::vec4(1.0f);
    std::optional<std::string>                   group;
    std::optional<std::string>                   name;
    glm::vec3                                    scale         = glm::vec3(1.0f);
    bool                                         useTexture    = false;
    std::optional<TextureHandle>                 texture_handle;
    std::optional<ecs::MultiTextureComponent>    multi_texture;
    std::optional<ecs::AnimationSet>             animationSet;
    std::optional<ecs::BehaviorComponent>        behavior;
    std::optional<float>                         health;
    std::unordered_map<std::string, std::string> animationSoundPaths;
};

struct OptionsheetRessourses {
    std::string                    styleSheet_file = "empty";
    glm::vec3                      scale           = glm::vec3(1.0f);
    std::optional<ecs::Rigidbody>  rigidbody;
    std::optional<ecs::CollisionBody> collision_body;
    bool                           visible         = false;
};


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
    std::optional<ecs::MultiTextureComponent> parseMulti() const;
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
    std::unordered_map<std::string, std::string> soundPaths;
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


// ─── Orchestratoren ──────────────────────────────────────────────────────────

class OptionsResourceParser {
public:
    OptionsheetRessourses parse(const StyleMap& styleMap) const;
private:
    std::string                       parseStylesheetReference(const StyleMap& styleMap) const;
    bool                              parseVisibility         (const StyleMap& styleMap) const;
    glm::vec3                         parseScale              (const StyleMap& styleMap) const;
    std::optional<ecs::Rigidbody>     parsePhysics            (const StyleMap& styleMap) const;
    std::optional<ecs::CollisionBody> parseCollision          (const StyleMap& styleMap) const;
};

class StyleResourceParser {
public:
    StylesheetResourses parse(const StyleMap& styleMap) const;
private:
    MeshHandle        parseMesh          (const StyleMap& styleMap) const;
    ShaderType        parseShader        (const StyleMap& styleMap) const;
    TextureHandle     parseTexture       (const StyleMap& styleMap) const;
    std::optional<ecs::MultiTextureComponent> parseMultiTexture(const StyleMap& styleMap) const;
    glm::vec4         parseColor         (const StyleMap& styleMap) const;
    glm::vec3         parseScale         (const StyleMap& styleMap) const;
    AnimationParseResult parseAnimation  (const StyleMap& styleMap) const;
    bool              parseUseTexture    (const StyleMap& styleMap) const;
    std::string       parseGroup         (const StyleMap& styleMap) const;
    std::optional<ecs::BehaviorComponent> parseBehavior(const StyleMap& styleMap) const;
    std::optional<float>                  parseHealth  (const StyleMap& styleMap) const;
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
