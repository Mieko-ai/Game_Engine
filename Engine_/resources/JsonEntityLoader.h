#pragma once
#include <string>
#include "loading/LoadTypes.h"
#include "core/StyleParser.h"

// Lädt Entity-Ressourcen aus einer einzelnen .json-Datei.
// Die JSON-Logik ist hier isoliert, damit andere Loader-Formate (z.B. XML)
// parallel ohne Änderungen an ResourceLoader hinzugefügt werden können.
class JsonEntityLoader {
public:
    EntityResources load(const std::string& jsonFilePath) const;

    // Flacht das entity-JSON in eine flache StyleMap ab.
    StyleMap jsonToStyleMap(const std::string& filePath) const;
};
