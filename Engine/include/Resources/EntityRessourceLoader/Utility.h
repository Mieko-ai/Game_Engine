#pragma once
#include <string>
#include <optional>

#include <glm/vec3.hpp>
#include "core/StyleParser.h"  // StyleMap, StyleParser::get<T>

#include <glm/glm.hpp>

#include "Ecs/EcsComponents.h"
#include "Resources/ShaderLibary.h"


// ─────────────────────────────────────────────────────────────────────────────
//  StyleValueReader  –  typsicherer Zugriff auf StyleMap-Einträge
//  Speichert die Map by value → kein dangling reference möglich,
//  egal wie lange der Reader lebt oder wohin er kopiert/moved wird.
// ─────────────────────────────────────────────────────────────────────────────
class StyleValueReader {
public:
    explicit StyleValueReader(const StyleMap& styleMap)
        : m_map(styleMap) {}          // kopiert die Map einmal

    explicit StyleValueReader(StyleMap&& styleMap)
        : m_map(std::move(styleMap)) {} // move-Konstruktor: kein Copy-Overhead

    std::optional<float>       readFloat  (const std::string& key) const;
    std::optional<int>         readInt    (const std::string& key) const;
    std::optional<bool>        readBool   (const std::string& key) const;
    std::optional<std::string> readString (const std::string& key) const;
    std::optional<glm::vec4>   readColor  (const std::string& key) const;
    glm::vec3                  readVec3   (const std::string& prefix) const;

    // Liest float oder int – was auch immer im File steht
    std::optional<float>       readNumeric(const std::string& key) const;

    bool exists(const std::string& key) const;

private:
    StyleMap m_map;   // ← by value, kein &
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

    // "animation.walk.frameCount"  →  clipName="walk"  property="frameCount"
    static bool extractAnimationKeyParts(const std::string& fullKey,
                                         std::string&       clipName,
                                         std::string&       property);

    // "collision.box.3.width"  →  3
    static int extractCollisionIndex(const std::string& key);
};


// ─────────────────────────────────────────────────────────────────────────────
//  EnumConverter  –  String → Enum
// ─────────────────────────────────────────────────────────────────────────────
class EnumConverter {
public:
    static ShaderType      toShaderType    (const std::string& s);
    static CollisionLayer  toCollisionLayer(const std::string& s);
    static ColliderType    toColliderType  (const std::string& s);

    // Parst "LAYER_PLAYER|LAYER_WALL" zu kombinierter Maske
    static uint32_t parseMask(const std::string& maskString);
};