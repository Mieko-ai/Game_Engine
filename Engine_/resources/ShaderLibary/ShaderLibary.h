#pragma once

#include <string>
#include <unordered_map>
#include <vector>
#include <memory_resource>


#include "../../render/Shader.h"


// Welcher Shader wird wofür benutzt
enum class ShaderType {
    NONE = -1,
    ENTITY_SHADER,
    GLOWING_2D_SHADER,
    LINES_SHADER,
    ROPE_SHADER,
    LIGHT_SHADER,
    COLOUR_SHADER,
    CHUNK_SHADER,
    CHUNK_REGION_SHADER,
    CHUNK_FARREGION_SHADER, // Fern-Region-Pool (MDI), Origin als Instanz-Attribut
    SKYBOX_SHADER,
    SKINNED_ENTITY_SHADER
};

struct ShaderResEntry {
    ShaderType type;
    const char *vertex;
    const char *fragment;
};

static std::vector<ShaderResEntry> SHADER_PATH_TABLE{
    {
        {
            ShaderType::ENTITY_SHADER,
            "assets/shaders/vertex_shader.glsl",
            "assets/shaders/fragment_shader.glsl"
        },
        {
            ShaderType::GLOWING_2D_SHADER,
            "assets/alteShaders/vertex_shader_light.glsl",
            "assets/alteShaders/outlineColor_fragmentShader.glsl"
        },
        {
            ShaderType::LINES_SHADER,
            "assets/alteShaders/vertex_shaderLines.glsl",
            "assets/alteShaders/fragment_shaderLines.glsl"
        },
        {
            ShaderType::ROPE_SHADER,
            "assets/alteShaders/vertex_shader_rope.glsl",
            "assets/alteShaders/fragment_shader_rope.glsl"
        },
        {
            ShaderType::LIGHT_SHADER,
            "assets/alteShaders/vertex_shader_light.glsl",
            "assets/alteShaders/fragment_shader_light.glsl"
        },
        {
            ShaderType::COLOUR_SHADER,
            "assets/alteShaders/vertex_shader_light.glsl",
            "assets/alteShaders/fragment_shader_light_colour.glsl"
        },
        {
            ShaderType::CHUNK_SHADER,
            "assets/shaders/chunk_vert.glsl",
            "assets/shaders/chunk_frag.glsl"
        },
        {
            ShaderType::CHUNK_REGION_SHADER,
            "assets/shaders/chunk_region_vert.glsl",
            "assets/shaders/chunk_frag.glsl"
        },
        {
            ShaderType::CHUNK_FARREGION_SHADER,
            "assets/shaders/chunk_farregion_vert.glsl",
            "assets/shaders/chunk_frag.glsl"
        },
        {
            ShaderType::SKYBOX_SHADER,
            "assets/shaders/skybox_vert.glsl",
            "assets/shaders/skybox_frag.glsl"
        },
        {
            ShaderType::SKINNED_ENTITY_SHADER,
            "assets/shaders/skinned_entity_vertex.glsl",
            "assets/shaders/fragment_shader.glsl"
        }
    }
};


class ShaderLibrary {
public:
    static void init(std::pmr::memory_resource *memoryResource = std::pmr::get_default_resource());

    static Shader &get(ShaderType type);

    static const void bind(ShaderType type);

    static ShaderType getShaderTypeFromString(std::string shaderName);

private:
    static std::unordered_map<ShaderType, Shader> shaderPrograms;
};
