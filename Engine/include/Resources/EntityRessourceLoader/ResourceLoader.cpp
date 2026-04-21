#include "ResourceLoader.h"
#include "Parsers.h"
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