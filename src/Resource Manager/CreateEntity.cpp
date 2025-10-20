//
// Created by Konstantin on 14.09.2025.
//

#include "../../include/Resource Manager/CreateEntity.h"

#include "../../include/core/StyleParser.h"
#include "ecs/World_Entities.h"
#include "../../include/Resource Manager/EntityManager.h"
#include "../../include/Resource Manager/MeshLibrary.h"


using namespace ecs;
StylesheetResourses CreateEntity::createEntityFromStyle( const std::string& stylePath){

    StylesheetResourses res;
    StyleMap st = StyleParser::parseFile(stylePath);

    // Entity anlegen

    // Mesh wählen
    if(auto meshName = StyleParser::get<std::string>(st, "mesh")){
        res.meshname = meshName.value();
    }


    // Größe/Scale
    // Größe/Scale
    if (auto sizeF = StyleParser::get<float>(st, "size")) {
        res.scale = glm::vec3(*sizeF);
    } else if (auto sizeI = StyleParser::get<int>(st, "size")) {
        res.scale =  glm::vec3(static_cast<float>(*sizeI));
    }


    // Material/Farbe
    if(auto col = StyleParser::get<ColorRGBA8>(st, "color")){
        // Beispiel: in Material/Uniform ablegen
        glm::vec4 rgba = glm::vec4(col->r/255.0f, col->g/255.0f, col->b/255.0f, col->a/255.0f);
        res.color = rgba;
    }

    // Optional: Name/Flags
    if(auto n = StyleParser::get<std::string>(st, "name")){
        res.name = n.value();
    }

    if (auto texturUse = StyleParser::get<bool>(st, "useTexture")) {
       res.useTexture = *texturUse;
    }
    /*
    if(auto dbl = StyleParser::get<bool>(st, "doubleSided")){
        world.renderFlags.emplace(id, RenderFlags{ .doubleSided = *dbl });
    }
    if(auto opF = StyleParser::get<float>(st, "opacity")){
        world.materials.emplace(id, Material{ .opacity = *opF });
    }
    */

    return res;
}
