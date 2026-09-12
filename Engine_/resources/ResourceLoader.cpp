#include "resources/ResourceLoader.h"
#include "resources/JsonEntityLoader.h"
#include "resources/Parsers.h"
#include "core/StyleParser.h"
#include <stdexcept>


// ─────────────────────────────────────────────────────────────────────────────
//  ResourceLoader
// ─────────────────────────────────────────────────────────────────────────────

EntityResources ResourceLoader::loadEntity(const std::string& filePath) const {
    JsonEntityLoader jsonLoader;
    return jsonLoader.load(filePath);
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
    if (filePath.empty())
        throw std::runtime_error("ResourceLoader: Leerer Dateipfad übergeben.");
    return StyleParser::parseFile(filePath);
}
