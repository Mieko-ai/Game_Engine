#pragma once
#include <string>
#include "resources/Parsers.h"
#include "resources/ResourceData.h"
#include "loading/LoadTypes.h"
#include "core/StyleParser.h"

// ─────────────────────────────────────────────────────────────────────────────
//  ResourceLoader  –  Top-Level-Orchestrator
//  Kennt nur Dateipfade und die Parser. Keine Parsing-Details hier.
//  JSON-Laden wird an JsonEntityLoader delegiert.
// ─────────────────────────────────────────────────────────────────────────────
class ResourceLoader {
public:
    // Lädt eine Entität aus einer einheitlichen JSON-Asset-Datei.
    EntityResources       loadEntity  (const std::string& filePath) const;

    // Legacy: wird noch von WorldBase_old über EntityLoader genutzt.
    OptionsheetRessourses loadOptions (const std::string& filePath) const;
    StylesheetResourses   loadStyle   (const std::string& filePath) const;

    SceneResources        loadSzenen  (const std::string& filePath) const;

private:
    StyleMap loadAndValidateFile(const std::string& filePath) const;

    StyleMap loadEntityJsonAsStyleMap(const std::string &filePath) const;

    OptionsResourceParser m_optionsParser;
    StyleResourceParser   m_styleParser;
};
