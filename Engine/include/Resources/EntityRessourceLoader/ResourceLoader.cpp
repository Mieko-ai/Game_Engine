#include "ResourceLoader.h"
#include "Parsers.h"
#include <stdexcept>

#include "Resources/EntityLoadComonents.h"
#include "Resources/ShaderLibary.h"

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

StyleMap ResourceLoader::loadAndValidateFile(const std::string& filePath) const {
    if (filePath.empty()) {
        throw std::runtime_error("ResourceLoader: Leerer Dateipfad übergeben.");
    }
    return StyleParser::parseFile(filePath);
}


// ─────────────────────────────────────────────────────────────────────────────
//  OptionsResourceParser
// ─────────────────────────────────────────────────────────────────────────────

OptionsheetRessourses OptionsResourceParser::parse(const StyleMap& styleMap) const {
    OptionsheetRessourses res;
    res.stylesheetReference = parseStylesheetReference(styleMap);
    res.visible             = parseVisibility(styleMap);
    res.scale               = parseScale(styleMap);
    res.physics             = parsePhysics(styleMap);
    res.collision           = parseCollision(styleMap);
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

std::optional<glm::vec3> OptionsResourceParser::parseScale(const StyleMap& styleMap) const {
    StyleValueReader reader(styleMap);
    TransformParser  parser(reader);
    return parser.parseScale();
}

std::optional<PhysicsResource> OptionsResourceParser::parsePhysics(const StyleMap& styleMap) const {
    StyleValueReader       reader(styleMap);
    PhysicsResourceParser  parser(reader);
    return parser.parse();
}

std::optional<CollisionResource> OptionsResourceParser::parseCollision(const StyleMap& styleMap) const {
    StyleValueReader         reader(styleMap);
    CollisionResourceParser  parser(reader);
    return parser.parse();
}


// ─────────────────────────────────────────────────────────────────────────────
//  StyleResourceParser
// ─────────────────────────────────────────────────────────────────────────────

StylesheetResourses StyleResourceParser::parse(const StyleMap& styleMap) const {
    StylesheetResourses res;
    res.shaderID= parseShader   (styleMap);
    res.texture    = parseTexture  (styleMap);
    res.color      = parseColor    (styleMap);
    res.scale      = parseScale    (styleMap);
    res.animation  = parseAnimation(styleMap);
    res.useTexture = parseUseTexture(styleMap);
    res.group      = parseGroup    (styleMap);
    return res;
}

ShaderType StyleResourceParser::parseShader(const StyleMap& styleMap) const {
    StyleValueReader reader(styleMap);
    ShaderParser     parser(reader);
    return parser.parse();
}

TextureResource StyleResourceParser::parseTexture(const StyleMap& styleMap) const {
    StyleValueReader reader(styleMap);
    TextureParser    parser(reader);
    return parser.parse(); // wirft bei ungültigen Parametern
}

glm::vec4 StyleResourceParser::parseColor(const StyleMap& styleMap) const {
    StyleValueReader reader(styleMap);
    MaterialParser   parser(reader);
    return parser.parseColor();
}

glm::vec3 StyleResourceParser::parseScale(const StyleMap& styleMap) const {
    StyleValueReader reader(styleMap);
    ScaleParser      parser(reader);
    return parser.parse();
}

AnimationResource StyleResourceParser::parseAnimation(const StyleMap& styleMap) const {
    StyleValueReader reader(styleMap);
    AnimationParser  parser(reader);
    return parser.parse(styleMap); // AnimationParser braucht die StyleMap für Key-Iteration
}

bool StyleResourceParser::parseUseTexture(const StyleMap& styleMap) const {
    StyleValueReader reader(styleMap);
    return reader.readBool("useTexture").value_or(false);
}

std::string StyleResourceParser::parseGroup(const StyleMap& styleMap) const {
    StyleValueReader reader(styleMap);
    return reader.readString("group").value_or("");
}
