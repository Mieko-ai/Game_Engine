//
// Created by Konstantin on 14.09.2025.
//

#include "../../include/boxen/CreateEntity.h"

#include "../../include/boxen/StyleParser.h"
#include "ecs/EntityData.h"
#include "ecs/WorldEntitie.h"
#include "ecs/EntityManager.h"
#include "ecs/MeshLibrary.h"


using namespace ecs;
int CreateEntity::createEntityFromStyle(WorldEntitie& world, EntityData& entity_data, EntityManager& em, const std::string& stylePath, std::string name){
    StyleMap st = StyleParser::parseFile(stylePath + name);

    // Entity anlegen
    Entity id = em.createEntity();
    DataID dataID = em.createORGetDataEntity(name);

    world.entityDataID.insert(id, EntityDataID{dataID});


    // Mesh wählen
    if(auto meshName = StyleParser::get<std::string>(st, "mesh")){
        int meshID = MeshLibrary::getOrCreateID(meshName.value());
     //   MeshKey key{*meshName, 0, 0};
     //   Handle h = world.meshPool.acquire(key);
     //   world.meshHandles.insert_or_assign(id, MeshHandle{h});
    entity_data.meshes.emplace(dataID, MeshId{meshID});
    }


    // Größe/Scale
    // Größe/Scale
    world.transforms.emplace(id, Transformation{});
    if (auto sizeF = StyleParser::get<float>(st, "size")) {
        world.transforms.get(id).scale = glm::vec3(*sizeF);
    } else if (auto sizeI = StyleParser::get<int>(st, "size")) {
        world.transforms.get(id).scale = glm::vec3(static_cast<float>(*sizeI));
    }


    // Material/Farbe
    if(auto col = StyleParser::get<ColorRGBA8>(st, "color")){
        // Beispiel: in Material/Uniform ablegen
        glm::vec4 rgba = glm::vec4(col->r/255.0f, col->g/255.0f, col->b/255.0f, col->a/255.0f);
        world.colors.emplace(id, Color{rgba});
    }

    // Optional: Name/Flags
    if(auto n = StyleParser::get<std::string>(st, "name")){
        world.names.emplace(id, Name{*n});
    }

    if (auto texturUse = StyleParser::get<bool>(st, "useTexture")) {
        world.useTextures.emplace(id, UseTexture{*texturUse});
    }
    /*
    if(auto dbl = StyleParser::get<bool>(st, "doubleSided")){
        world.renderFlags.emplace(id, RenderFlags{ .doubleSided = *dbl });
    }
    if(auto opF = StyleParser::get<float>(st, "opacity")){
        world.materials.emplace(id, Material{ .opacity = *opF });
    }
    */

    return id;
}
