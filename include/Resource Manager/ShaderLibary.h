#pragma once

#include <array>
#include <string>
#include <unordered_map>
#include <vector>
#include <memory_resource>
#include <optional>
#include <stdexcept>

#include "core/Shader.h"


// Welcher Shader wird wofür benutzt
enum class ShaderType {
    NONE = -1,
    ENTITY_SHADER,
    GLOWING_2D_SHADER,
};

struct ShaderResEntry {
    ShaderType type;
    const char* vertex;
    const char* fragment;
};

static std::vector<ShaderResEntry> SHADER_PATH_TABLE {{
    { ShaderType::ENTITY_SHADER,     "assets/shaders/vertex_shader.glsl", "assets/shaders/fragment_shader.glsl" },
    { ShaderType::GLOWING_2D_SHADER, "assets/shaders/vertex_shader.glsl",   "assets/shaders/outlineColor_framentShader.glsl" }
}};



class ShaderLibrary {
public:
    static void init(std::pmr::memory_resource* memoryResource = std::pmr::get_default_resource());

    static const Shader& get(ShaderType type);

    static const void bind(ShaderType type);

    static ShaderType getShaderType(std::string shaderName);

private:

    static std::unordered_map<ShaderType, Shader> shaderPrograms;

};
