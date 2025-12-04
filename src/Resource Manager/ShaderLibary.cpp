//
// Created by Konstantin on 24.11.2025.
//

#include "../../include/Resource Manager/ShaderLibary.h"

#define MAGIC_ENUM_NO_CHECK_SUPPORT
#include <magic_enum.hpp>

#include <iostream>
#include <optional>
#include <ostream>

std::unordered_map<ShaderType, Shader> ShaderLibrary::shaderPrograms{};


void ShaderLibrary::init(std::pmr::memory_resource *memoryResource) {
    for (const auto &shader_path: SHADER_PATH_TABLE) {
        Shader temp(shader_path.vertex, shader_path.fragment);

        shaderPrograms.emplace(shader_path.type, temp);
    }
}

const Shader &ShaderLibrary::get(ShaderType type) {
    return shaderPrograms.at(type);
}

const void ShaderLibrary::bind(ShaderType type) {
    Shader &shader = ShaderLibrary::shaderPrograms.at(type);
    shader.use();
}

ShaderType shaderTypeFromString(std::string shaderName) {
    //    erwartet exakt den Enum-Namen ("ENTITY_SHADER", "GLOWING_2D_SHADER", ...)
    return magic_enum::enum_cast<ShaderType>(shaderName)
         .value_or(ShaderType::NONE); // default
}
