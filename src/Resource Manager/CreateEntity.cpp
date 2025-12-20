//
// Created by Konstantin on 14.09.2025.
//

#include "../../include/Resource Manager/CreateEntity.h"

#include "createScaleStyle.h"
#include "magic_enum.hpp"
#include "../../include/core/StyleParser.h"
#include "ecs/Ecs_Datenbank.h"
#include "../../include/ecs/EntityManager.h"
#include "../../include/Resource Manager/MeshLibrary.h"
#include "../../include/Resource Manager/TextureManager.h"
#include "ecs/Entity_Loader.h"
#include "Resource Manager/createAnimationStyle.h"
#include "Resource Manager/ShaderLibary.h"


using namespace ecs;




StylesheetResourses CreateEntity::createEntityFromStyle(const std::string &stylePath) {
    StylesheetResourses res;
    StyleMap st = StyleParser::parseFile(stylePath);


    // Mesh wählen
    if (auto meshName = StyleParser::get<std::string>(st, "mesh")) {
        res.meshname = meshName.value();
    }

    //    std::cout << "hello" << std::endl;
    if (auto shaderID = StyleParser::get<std::string>(st, "shader")) {

        // std::string -> ShaderType
        auto shaderTypeOpt = magic_enum::enum_cast<ShaderType>(shaderID.value());
      //  printf("ShaderType: %d\n", shaderTypeOpt.value_or(ShaderType::NONE)); // -> 1 (ShaderType::ENTITY_SHADER = 1,
        res.shaderID = shaderTypeOpt.value_or(ShaderType::NONE);

    }

    //Textur laden:
    std::string texturePath;
    int height, width;
    int frameCount;

    if (auto texPath = StyleParser::get<std::string>(st, "texturePath")) {
        texturePath = texPath.value();
    }
    if (auto texHeight = StyleParser::get<int>(st, "textureHeight")) {
        height = texHeight.value();
    }
    if (auto texWidth = StyleParser::get<int>(st, "textureWidth")) {
        width = texWidth.value();
    }
    if (auto texFrameCount = StyleParser::get<int>(st, "textureFrameCount")) {
        frameCount = texFrameCount.value();
    }
    if (!texturePath.empty() && width > 0 && height > 0 && frameCount > 0) {
        // Alles okay → Methode ausführen
        res.texture_handle = TextureManager::enqueueLoadRequest(texturePath, width, height, frameCount);
    } else {
        // Fehlerfall → Fehlermeldung oder Exception
        std::cerr << "Fehler: Ungültige Texturparameter! "
                  << "(Pfad='" << texturePath << "', "
                  << "Breite=" << width << ", "
                  << "Höhe=" << height << ", "
                  << "Frames=" << frameCount << ")\n";
        throw std::runtime_error("Ungültige Texturparameter übergeben.");
    }



    // Größe/Scale
    // Größe/Scale
    if (auto sizeF = StyleParser::get<float>(st, "size")) {
        res.scale= createScaleStyle::extractScaleFromStyle(st, sizeF.value());
    } else if (auto sizeI = StyleParser::get<int>(st, "size")) {
        res.scale = createScaleStyle::extractScaleFromStyle(st, (static_cast<float>(*sizeI)));

    }



    // Material/Farbe
    if (auto col = StyleParser::get<ColorRGBA8>(st, "color")) {
        // Beispiel: in Material/Uniform ablegen
        glm::vec4 rgba = glm::vec4(col->r / 255.0f, col->g / 255.0f, col->b / 255.0f, col->a / 255.0f);
        res.color = rgba;
    }

    // Optional: Name/Flags
    if (auto n = StyleParser::get<std::string>(st, "name")) {
        res.name = n.value();
    }

    if (auto texturUse = StyleParser::get<bool>(st, "useTexture")) {
        res.useTexture = texturUse.value();
    }
    /*
    if(auto dbl = StyleParser::get<bool>(st, "doubleSided")){
        world.renderFlags.emplace(id, RenderFlags{ .doubleSided = *dbl });
    }
    if(auto opF = StyleParser::get<float>(st, "opacity")){
        world.materials.emplace(id, Material{ .opacity = *opF });
    }
    */


    res.animationSet = createAnimationStyle::extractAnimationSetFromStyle(st);

    return res;
}
