#pragma once
#include "loading/ResourceData.h"
#include "loading/ValueReader.h"
#include "resources/TexturLibary/TextureManager.h"
#include "resources/MeshLibary/MeshLibrary.h"
#include "loading/LoadTypes.h" // ParsedCollider

// ─────────────────────────────────────────────────────────────────────────────
//  Einzelparser über die geflachte JSON-StyleMap.
//  Sie liefern reine Werte — welches Component daraus wird, entscheidet
//  resources/ComponentBindings.cpp über die ComponentRegistry.
// ─────────────────────────────────────────────────────────────────────────────


// ─── Physik-/Collision-Parser ─────────────────────────────────────────────────

class CollisionResourceParser {
public:
    explicit CollisionResourceParser(StyleValueReader reader);
    // Liste geparster Collider (je Collider eine Typ-Liste). Leer = kein Collider.
    std::vector<ParsedCollider> parse() const;
private:
    // Parst genau einen collision.collider.<i>.* Block; false = kein weiterer.
    bool parseOne(int index, ParsedCollider& out) const;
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

class ModelParser {
public:
    explicit ModelParser(StyleValueReader reader);
    ModelHandle parse() const;
private:
    StyleValueReader m_reader;
};

class SkeletalAnimationParser {
public:
    explicit SkeletalAnimationParser(StyleValueReader reader);
    ecs::SkeletalAnimationComponent parse() const;
    // Die ganze Zustandstabelle aus "skeletalAnimation.clips.<state>.<feld>".
    // Braucht die rohe Map, weil die Zustandsnamen erst daraus hervorgehen.
    ecs::SkeletalClipLibrary parseLibrary(const StyleMap& styleMap) const;
private:
    StyleValueReader m_reader;
};


// Fuss-IK-Einstellungen des Animationsblatts (Gelenknamen + Regler).
class FootIkParser {
public:
    explicit FootIkParser(StyleValueReader reader);
    // nullopt, wenn das Blatt keinen foot_ik-Abschnitt hat.
    std::optional<ecs::FootIk> parse() const;
private:
    StyleValueReader m_reader;
};


// Masken und Layer des Animationsblatts. Braucht die rohe Map, weil Masken-
// und Layernamen erst aus den Keys hervorgehen.
class AnimationLayersParser {
public:
    explicit AnimationLayersParser(StyleValueReader reader);
    ecs::AnimationLayers parse(const StyleMap& styleMap) const;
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
