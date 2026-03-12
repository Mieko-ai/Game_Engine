#include "Utility.h"

#include <algorithm>
#include <sstream>
#include "magic_enum.hpp"
#include "glm/vec4.hpp"

// ─────────────────────────────────────────────────────────────────────────────
//  StyleValueReader
// ─────────────────────────────────────────────────────────────────────────────

StyleValueReader::StyleValueReader(const StyleMap& styleMap)
    : m_map(styleMap) {}

std::optional<float> StyleValueReader::readFloat(const std::string& key) const {
    return StyleParser::get<float>(m_map, key);
}

std::optional<int> StyleValueReader::readInt(const std::string& key) const {
    return StyleParser::get<int>(m_map, key);
}

std::optional<bool> StyleValueReader::readBool(const std::string& key) const {
    return StyleParser::get<bool>(m_map, key);
}

std::optional<std::string> StyleValueReader::readString(const std::string& key) const {
    return StyleParser::get<std::string>(m_map, key);
}

std::optional<glm::vec4> StyleValueReader::readColor(const std::string& key) const {
    if (auto col = StyleParser::get<ColorRGBA8>(m_map, key)) {
        return glm::vec4(
            col->r / 255.0f,
            col->g / 255.0f,
            col->b / 255.0f,
            col->a / 255.0f
        );
    }
    return glm::vec4(1);
}

glm::vec3 StyleValueReader::readVec3(const std::string& prefix) const {
    glm::vec3 result(0.0f);
    if (auto x = readNumeric(prefix + ".x")) result.x = *x;
    if (auto y = readNumeric(prefix + ".y")) result.y = *y;
    if (auto z = readNumeric(prefix + ".z")) result.z = *z;
    return result;
}

std::optional<float> StyleValueReader::readNumeric(const std::string& key) const {
    if (auto f = readFloat(key))  return *f;
    if (auto i = readInt(key))    return static_cast<float>(*i);
    return std::nullopt;
}

bool StyleValueReader::exists(const std::string& key) const {
    return m_map.find(key) != m_map.end();
}

// ─────────────────────────────────────────────────────────────────────────────
//  KeyParser
// ─────────────────────────────────────────────────────────────────────────────

bool KeyParser::startsWith(const std::string& full, const std::string& prefix) {
    if (full.size() < prefix.size()) return false;
    return std::equal(prefix.begin(), prefix.end(), full.begin());
}

bool KeyParser::splitOnce(const std::string& text,
                          char               delimiter,
                          std::string&       leftOut,
                          std::string&       rightOut) {
    const size_t pos = text.find(delimiter);
    if (pos == std::string::npos) return false;
    leftOut  = text.substr(0, pos);
    rightOut = text.substr(pos + 1);
    return true;
}

bool KeyParser::extractAnimationKeyParts(const std::string& fullKey,
                                          std::string&       clipName,
                                          std::string&       property) {
    // Erwartet: "animation.<clipName>.<property>"
    const std::string prefix = "animation.";
    if (!startsWith(fullKey, prefix)) return false;

    const std::string afterPrefix = fullKey.substr(prefix.size());
    return splitOnce(afterPrefix, '.', clipName, property);
}

int KeyParser::extractCollisionIndex(const std::string& key) {
    // Erwartet z.B. "collision.box.3.width" → gibt 3 zurück
    std::string left, right;
    if (!splitOnce(key, '.', left, right)) return -1;  // "collision"
    if (!splitOnce(right, '.', left, right)) return -1; // "box"
    if (!splitOnce(right, '.', left, right)) return -1; // "3"
    try { return std::stoi(left); }
    catch (...) { return -1; }
}

// ─────────────────────────────────────────────────────────────────────────────
//  EnumConverter
// ─────────────────────────────────────────────────────────────────────────────

ShaderType EnumConverter::toShaderType(const std::string& s) {
    return magic_enum::enum_cast<ShaderType>(s).value_or(ShaderType::NONE);
}

CollisionLayer EnumConverter::toCollisionLayer(const std::string& s) {
    return magic_enum::enum_cast<CollisionLayer>(s).value_or(LAYER_ENTITY);
}

ColliderType EnumConverter::toColliderType(const std::string& s) {
    return magic_enum::enum_cast<ColliderType>(s).value_or(ColliderType::Solid);
}

uint32_t EnumConverter::parseMask(const std::string& maskString) {
    uint32_t mask = 0;
    std::stringstream ss(maskString);
    std::string token;

    while (std::getline(ss, token, '|')) {
        // Whitespace entfernen
        token.erase(std::remove_if(token.begin(), token.end(), ::isspace), token.end());
        if (auto layer = magic_enum::enum_cast<CollisionLayer>(token)) {
            mask |= static_cast<uint32_t>(layer.value());
        }
    }
    return mask;
}
