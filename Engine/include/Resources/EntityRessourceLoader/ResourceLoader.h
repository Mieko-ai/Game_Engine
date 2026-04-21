#pragma once
#include <string>

#include "Parsers.h"
#include "ResourceData.h"
#include "core/StyleParser.h"
#include "Resources/ShaderLibary.h"
#include "Resources/EntityLoadComonents.h"
// ─────────────────────────────────────────────────────────────────────────────
//  OptionsResourceParser
//  Orchestriert: TransformParser, PhysicsResourceParser, CollisionResourceParser
// ─────────────────────────────────────────────────────────────────────────────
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


// ─────────────────────────────────────────────────────────────────────────────
//  StyleResourceParser
//  Orchestriert: ShaderParser, TextureParser, MaterialParser,
//                ScaleParser, AnimationParser
// ─────────────────────────────────────────────────────────────────────────────
class StyleResourceParser {
public:
    StylesheetResourses parse(const StyleMap& styleMap) const;

private:
    MeshHandle        parseMesh       (const StyleMap& styleMap) const;
    ShaderType        parseShader     (const StyleMap& styleMap) const;
    TextureHandle     parseTexture    (const StyleMap& styleMap) const;
    glm::vec4         parseColor      (const StyleMap& styleMap) const;
    glm::vec3         parseScale      (const StyleMap& styleMap) const;
    AnimationParseResult parseAnimation  (const StyleMap& styleMap) const;
    bool              parseUseTexture (const StyleMap& styleMap) const;
    std::string       parseGroup      (const StyleMap& styleMap) const;
    std::optional<ecs::BehaviorComponent> parseBehavior(const StyleMap& styleMap) const;
    std::optional<float>                  parseHealth  (const StyleMap& styleMap) const;
};


// ─────────────────────────────────────────────────────────────────────────────
//  ResourceLoader  –  Top-Level-Orchestrator
//  Kennt nur Dateipfade und die Parser. Keine Parsing-Details hier.
// ─────────────────────────────────────────────────────────────────────────────
class ResourceLoader {
public:
    OptionsheetRessourses loadOptions(const std::string& filePath) const;
    StylesheetResourses   loadStyle  (const std::string& filePath) const;
    SceneResources        loadSzenen (const std::string& filePath) const;

private:
    StyleMap loadAndValidateFile(const std::string& filePath) const;

    OptionsResourceParser m_optionsParser;
    StyleResourceParser   m_styleParser;
};