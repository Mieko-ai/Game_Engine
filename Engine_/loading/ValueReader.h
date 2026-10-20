#pragma once
#include <string>
#include <optional>

#include <glm/vec3.hpp>
#include <glm/glm.hpp>

#include "core/StyleParser.h"
#include <resources/EcsComponents.h>
#include "resources/ShaderLibary/ShaderLibary.h"


// ─────────────────────────────────────────────────────────────────────────────
//  StyleValueReader  –  typsicherer Zugriff auf StyleMap-Einträge
// ─────────────────────────────────────────────────────────────────────────────
class StyleValueReader {
public:
    explicit StyleValueReader(const StyleMap& styleMap)
        : m_map(styleMap) {}

    explicit StyleValueReader(StyleMap&& styleMap)
        : m_map(std::move(styleMap)) {}

    std::optional<float>       readFloat  (const std::string& key) const;
    std::optional<int>         readInt    (const std::string& key) const;
    std::optional<bool>        readBool   (const std::string& key) const;
    std::optional<std::string> readString (const std::string& key) const;
    std::optional<glm::vec4>   readColor  (const std::string& key) const;
    glm::vec3                  readVec3   (const std::string& prefix) const;
    std::optional<float>       readNumeric(const std::string& key) const;

    bool exists(const std::string& key) const;

private:
    StyleMap m_map;
};


// ─────────────────────────────────────────────────────────────────────────────
//  KeyParser  –  String-Operationen für Style-Keys
// ─────────────────────────────────────────────────────────────────────────────
class KeyParser {
public:
    static bool startsWith(const std::string& full, const std::string& prefix);

    static bool splitOnce(const std::string& text,
                          char              delimiter,
                          std::string&      leftOut,
                          std::string&      rightOut);

    static bool extractAnimationKeyParts(const std::string& fullKey,
                                         std::string&       clipName,
                                         std::string&       property);

    static int extractCollisionIndex(const std::string& key);
};


// ─────────────────────────────────────────────────────────────────────────────
//  EnumConverter  –  String → Enum
// ─────────────────────────────────────────────────────────────────────────────
class EnumConverter {
public:
    static ShaderType      toShaderType    (const std::string& s);
    static CollisionLayers toCollisionLayer(const std::string& s);
    static ColliderType    toColliderType  (const std::string& s);
    static uint32_t        parseMask       (const std::string& maskString);
};
