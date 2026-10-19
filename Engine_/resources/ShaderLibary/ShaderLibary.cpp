//
// Created by Konstantin on 24.11.2025.
//


#define MAGIC_ENUM_NO_CHECK_SUPPORT
#include "ShaderLibary.h"

#include <magic_enum.hpp>

#include <unordered_map>
#include <iostream>

std::unordered_map<ShaderType, Shader> ShaderLibrary::shaderPrograms{};


void ShaderLibrary::init(std::pmr::memory_resource *memoryResource) {
    int failed = 0;
    for (const auto &shader_path: SHADER_PATH_TABLE) {
        Shader temp(shader_path.vertex, shader_path.fragment);

        // Link-Status pro Eintrag protokollieren: fehlende Dateien bzw. nicht
        // gelinkte Programme fielen vorher nur als stiller glUseProgram(0) auf.
        if (!temp.valid()) {
            ++failed;
            std::cout << "[ShaderLibrary] FEHLT/LINKT NICHT: "
                      << magic_enum::enum_name(shader_path.type)
                      << "  (" << shader_path.vertex
                      << " | " << shader_path.fragment << ")\n";
        }

        shaderPrograms.emplace(shader_path.type, temp);
    }
    std::cout << "[ShaderLibrary] " << (SHADER_PATH_TABLE.size() - failed) << "/"
              << SHADER_PATH_TABLE.size() << " Programme gelinkt.\n";
}

Shader &ShaderLibrary::get(ShaderType type) {
    return shaderPrograms.at(type);
}

const void ShaderLibrary::bind(ShaderType type) {
    Shader &shader = ShaderLibrary::shaderPrograms.at(type);
    shader.use();
}

ShaderType ShaderLibrary::getShaderTypeFromString(std::string shaderName) {
    //    erwartet exakt den Enum-Namen ("ENTITY_SHADER", "GLOWING_2D_SHADER", ...)
    return magic_enum::enum_cast<ShaderType>(shaderName)
         .value_or(ShaderType::NONE); // default
}
