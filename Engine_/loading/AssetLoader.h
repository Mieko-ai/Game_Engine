#pragma once
#include <string>

#include "core/StyleParser.h"            // StyleMap
#include "loading/ComponentApplicator.h" // EntityResources
#include "loading/ResourceData.h"        // SceneResources

// ─────────────────────────────────────────────────────────────────────────────
//  AssetLoader  –  EINSTIEG: Datei auf dem Datenträger → Ladeergebnis
//
//  Die einzige Stelle, die Dateien für Entities und Szenen öffnet. Sie kennt
//  das JSON-Format (Flattening in eine Key-Wert-Map), aber keine Components:
//  welche Components aus der Map entstehen, entscheidet die ComponentRegistry
//  anhand der Bindings in ComponentBindings.cpp.
//
//  Ladekette (siehe loading/README.md):
//    CreateEntity → Loaderloop → EntityLoader → AssetLoader →
//    ComponentRegistry → ComponentBindings
// ─────────────────────────────────────────────────────────────────────────────
class AssetLoader {
public:
    // Entity aus einer .json-Asset-Datei. Läuft im Lade-Worker; das Ergebnis
    // wird im Update-Thread angewendet (EntityResources::applyToWorld).
    EntityResources loadEntity(const std::string& jsonFilePath) const;

    // Szene aus einer .scene-Datei: Name, Gravitation, Entity-Liste.
    SceneResources loadScene(const std::string& filePath) const;

    // Flacht eine Entity-JSON in die Key-Wert-Map ab, ohne Components zu
    // bauen — für Diagnose und Tests am Format.
    StyleMap entityJsonToStyleMap(const std::string& jsonFilePath) const;

private:
    StyleMap loadStyleFile(const std::string& filePath) const;
};
