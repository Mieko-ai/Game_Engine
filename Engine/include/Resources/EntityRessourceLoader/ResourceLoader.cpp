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
    std::cerr << "[loadStyle] " << filePath << " – " << styleMap.size() << " keys\n";
    for (const auto& [k, v] : styleMap)
        std::cerr << "  " << k << "\n";
    return m_styleParser.parse(styleMap);
}

SceneResources ResourceLoader::loadSzenen(const std::string& filePath) const {
    StyleMap styleMap = loadAndValidateFile(filePath);

    StyleValueReader      reader(styleMap);
    SceneParser           sceneParser(reader);
    SceneEntitiesParser   entitiesParser(styleMap);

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
//  ResourceLoader::parseSzeneFile() – Direktes Datei-Parsing
//
//  Format (flat-sequential):
//  scene.name: Level_01;
//  scene.gravity.x: 0;
//  scene.gravity.y: -9.8;
//  scene.gravity.z: 0;
//
//  name: wall_01;
//  option: assets/objekte/wall_01.option;
//  transform.position.x: 0.5;
//  transform.position.y: 6;
//  ...
//
//  name: wall_02;
//  ...
// ─────────────────────────────────────────────────────────────────────────────

SceneResources ResourceLoader::parseSzeneFile(const std::string& filePath) const {
    SceneResources result;
    result.sceneName = "Unnamed Scene";
    result.gravity = glm::vec3(0.0f, -9.8f, 0.0f);

    std::ifstream file(filePath);
    if (!file.is_open()) {
        throw std::runtime_error("ResourceLoader: Datei konnte nicht geöffnet werden: " + filePath);
    }

    std::string line;
    size_t lineNum = 0;
    EntityDescription currentEntity;
    bool hasCurrentEntity = false;


    while (std::getline(file, line)) {
        ++lineNum;

        // Strip Kommentare
        size_t commentPos = line.find('#');
        if (commentPos != std::string::npos) {
            line = line.substr(0, commentPos);
        }

        // Trim
        line = trim(line);
        if (line.empty()) {
            continue;
        }

        // Parse "key: value;" oder "key: value"
        std::string key, value;
        if (!parseLine(line, key, value)) {
            continue;
        }

        // ─────────────────────────────────────────────────────────────
        //  Globale Scene-Keys
        // ─────────────────────────────────────────────────────────────

        if (key == "scene.name") {
            result.sceneName = value;
            continue;
        }

        if (key == "scene.gravity.x") {
            try {
                result.gravity.x = std::stof(value);
            } catch (...) {}
            continue;
        }

        if (key == "scene.gravity.y") {
            try {
                result.gravity.y = std::stof(value);
            } catch (...) {}
            continue;
        }

        if (key == "scene.gravity.z") {
            try {
                result.gravity.z = std::stof(value);
            } catch (...) {}
            continue;
        }

        // ─────────────────────────────────────────────────────────────
        //  Entity-Blöcke beginnen mit "name:"
        // ─────────────────────────────────────────────────────────────

        if (key == "name") {
            // Pushe alte Entity wenn vorhanden
            if (hasCurrentEntity) {
                result.entities.push_back(currentEntity);
            }

            // Starte neue Entity
            currentEntity = EntityDescription();
            currentEntity.entityName = value;
            hasCurrentEntity = true;
            continue;
        }

        // ─────────────────────────────────────────────────────────────
        //  Entity-Properties
        // ─────────────────────────────────────────────────────────────

        if (hasCurrentEntity) {
            try {
                if (key == "option") {
                    currentEntity.optionFile = value;
                }
                else if (key == "transform.position.x") {
                    currentEntity.position.x = std::stof(value);
                }
                else if (key == "transform.position.y") {
                    currentEntity.position.y = std::stof(value);
                }
                else if (key == "transform.position.z") {
                    currentEntity.position.z = std::stof(value);
                }
                else if (key == "transform.rotation.x") {
                    currentEntity.rotation.x = std::stof(value);
                }
                else if (key == "transform.rotation.y") {
                    currentEntity.rotation.y = std::stof(value);
                }
                else if (key == "transform.rotation.z") {
                    currentEntity.rotation.z = std::stof(value);
                }
                else if (key == "transform.scale.x") {
                    currentEntity.scale.x = std::stof(value);
                }
                else if (key == "transform.scale.y") {
                    currentEntity.scale.y = std::stof(value);
                }
                else if (key == "transform.scale.z") {
                    currentEntity.scale.z = std::stof(value);
                }
            } catch (const std::exception& e) {
                std::cerr << "Fehler beim Parsen " << key << "=" << value << "\n";
            }
        }
    }

    // Letzte Entity pushen
    if (hasCurrentEntity) {
        result.entities.push_back(currentEntity);
    }


    return result;
}

// ─────────────────────────────────────────────────────────────────────────────
//  Hilfsmethoden
// ─────────────────────────────────────────────────────────────────────────────

std::string ResourceLoader::trim(const std::string& str) const {
    size_t start = str.find_first_not_of(" \t\n\r");
    if (start == std::string::npos) return "";
    size_t end = str.find_last_not_of(" \t\n\r");
    return str.substr(start, end - start + 1);
}

bool ResourceLoader::parseLine(const std::string& line, std::string& key, std::string& value) const {
    size_t colonPos = line.find(':');
    if (colonPos == std::string::npos) return false;

    key = trim(line.substr(0, colonPos));

    size_t semicolonPos = line.find(';', colonPos);
    if (semicolonPos == std::string::npos) {
        value = trim(line.substr(colonPos + 1));
    } else {
        value = trim(line.substr(colonPos + 1, semicolonPos - colonPos - 1));
    }

    return !key.empty() && !value.empty();
}


// ─────────────────────────────────────────────────────────────────────────────
//  OptionsResourceParser (unverändert)
// ─────────────────────────────────────────────────────────────────────────────

OptionsheetRessourses OptionsResourceParser::parse(const StyleMap& styleMap) const {
    OptionsheetRessourses res;
    res.styleSheet_file = parseStylesheetReference(styleMap);
    res.visible             = parseVisibility(styleMap);
    res.scale               = parseScale(styleMap);
    res.rigidbody           = parsePhysics(styleMap);
    res.collision_body      = parseCollision(styleMap);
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
    StyleValueReader reader(styleMap);
    ScaleParser  parser(reader);
    return parser.parse();
}

std::optional<ecs::Rigidbody> OptionsResourceParser::parsePhysics(const StyleMap& styleMap) const {
    StyleValueReader       reader(styleMap);
    PhysicsResourceParser  parser(reader);
    return parser.parse();
}

std::optional<ecs::CollisionBody> OptionsResourceParser::parseCollision(const StyleMap& styleMap) const {
    StyleValueReader         reader(styleMap);
    CollisionResourceParser  parser(reader);
    return parser.parse();
}


// ─────────────────────────────────────────────────────────────────────────────
//  StyleResourceParser (unverändert)
// ─────────────────────────────────────────────────────────────────────────────

StylesheetResourses StyleResourceParser::parse(const StyleMap& styleMap) const {
    StylesheetResourses res;
    res.mesh_handle   = parseMesh(styleMap);
    res.shaderID      = parseShader   (styleMap);
    res.texture_handle= parseTexture  (styleMap);
    res.color            = parseColor    (styleMap);
    res.scale            = parseScale    (styleMap);
    res.animationSet     = parseAnimation(styleMap);
    res.useTexture       = parseUseTexture(styleMap);
    res.group            = parseGroup    (styleMap);
    return res;
}

MeshHandle StyleResourceParser::parseMesh(const StyleMap& styleMap) const {
    StyleValueReader reader(styleMap);
    MeshParser     parser(reader);
    return parser.parse();
}

ShaderType StyleResourceParser::parseShader(const StyleMap& styleMap) const {
    StyleValueReader reader(styleMap);
    ShaderParser     parser(reader);
    return parser.parse();
}

TextureHandle StyleResourceParser::parseTexture(const StyleMap& styleMap) const {
    StyleValueReader reader(styleMap);
    TextureParser    parser(reader);
    return parser.parse();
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

ecs::AnimationSet StyleResourceParser::parseAnimation(const StyleMap& styleMap) const {
    StyleValueReader reader(styleMap);
    AnimationParser  parser(reader);
    return parser.parse(styleMap);
}

bool StyleResourceParser::parseUseTexture(const StyleMap& styleMap) const {
    StyleValueReader reader(styleMap);
    return reader.readBool("useTexture").value_or(false);
}

std::string StyleResourceParser::parseGroup(const StyleMap& styleMap) const {
    StyleValueReader reader(styleMap);
    return reader.readString("group").value_or("");
}