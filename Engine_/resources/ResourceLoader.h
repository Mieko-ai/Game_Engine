#pragma once
#include <string>
#include "resources/ResourceData.h"
#include "loading/LoadTypes.h"
#include "core/StyleParser.h"

// ─────────────────────────────────────────────────────────────────────────────
//  ResourceLoader  –  Top-Level-Orchestrator
//  Kennt nur Dateipfade. Entity-JSON geht an JsonEntityLoader, welche
//  Components daraus entstehen entscheidet die ComponentRegistry
//  (resources/ComponentBindings.cpp).
// ─────────────────────────────────────────────────────────────────────────────
class ResourceLoader {
public:
    // Lädt eine Entität aus einer einheitlichen JSON-Asset-Datei.
    EntityResources loadEntity(const std::string& filePath) const;

    SceneResources  loadSzenen(const std::string& filePath) const;

private:
    StyleMap loadAndValidateFile(const std::string& filePath) const;
};
