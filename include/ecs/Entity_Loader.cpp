//
// Created by Konstantin on 16.11.2025.
//

#include "Entity_Loader.h"

#include "world/WorldBase.h"

#include <iostream>


LoadResult Entity_Loader::loadCpuEntity(LoadRequest request) {

    LoadResult loadResult;
    loadResult.entityId = request.entityId;
    loadResult.position = request.position;

    // Style + Komponenten aufbauen
    // (du hattest try/catch auskommentiert -> ich lass defensiv drin)
    try {
        loadResult.loadedResources = CreateEntity::createEntityFromStyle(request.path);
    } catch (const std::exception &e) {
        loadResult.errorMsg =
                std::string("Fehler beim Erstellen der Entity aus '") +
                request.path + "': " + e.what();
    }


    //Todo Collider und Rigidbody von default entfernen
    //Collider / Rigidbody Default setzen
    ShapeKey boxShape;
    boxShape.type   = ecs::ShapeKey::Type::Box;
    boxShape.params = glm::vec3(0.5f); // half extents

    loadResult.loadedCollider  = Collider{ boxShape, glm::vec3(0.0f) };
    loadResult.loadedRigidbody = Rigidbody::Dynamic();

    // TODO: Hier später Meshdaten/Texture usw. vorbereiten,

    return loadResult;

}

GpuLoadRequest Entity_Loader::insertCPUData(LoadResult result, World_Entities &world_entities_ptr) {
    if (!result.errorMsg.empty()) {
        std::cerr << "CPU load failed for entity " << result.entityId << ": "
                  << result.errorMsg << "\n";
        GpuLoadRequest failedRequest{};
        failedRequest.entityId = result.entityId;
        failedRequest.errorMsg = result.errorMsg;
        failedRequest.valid = false;
        return failedRequest;
    }

    Entity id = result.entityId;
    //         std::cout << "ID: " << data.entityId << std::endl;
    world_entities_ptr.names.insert(id, ecs::Name{result.loadedResources.name});
    world_entities_ptr.colors.insert(id, ecs::Color{result.loadedResources.color});
    world_entities_ptr.useTextures.insert(id, ecs::UseTexture{result.loadedResources.useTexture});
    ecs::Transformation transformation = {
        result.position, result.loadedResources.rotation, result.loadedResources.scale
    };
    world_entities_ptr.transforms.insert(id, transformation);
    world_entities_ptr.colliders.insert(id, result.loadedCollider);
    world_entities_ptr.rigidbodies.insert(id, result.loadedRigidbody);

    //   world.addForce(id, glm::vec3(1000.0f, 0.0f, 1000.0f));

    //         std::cout << "Texture Handle: " << data.loadedResources.texture_handle << "\n";
    GpuLoadRequest request;
    request.entityId = id;
    request.texture_handle = result.loadedResources.texture_handle;
    request.mesh_path = result.loadedResources.meshname;
    request.animation_set = result.loadedResources.animationSet;


    //todo shaderID
    world_entities_ptr.shader_key.insert(id, ShaderId{0});

    return request;
}



void Entity_Loader::loadGpuEntity(GpuLoadRequest request, World_Entities &world_entities_ptr) {
    if (!request.valid) {
        std::cerr << "Skipping GPU load for entity " << request.entityId
                  << " because of earlier error: " << request.errorMsg << "\n";
        return;
    }
    TextureManager::processPendingUploads();

    MeshID meshID = MeshLibrary::getOrCreateID(request.mesh_path);
    //      std::cout << "meshes werden geladen: " << data.entityId << "\n";
    world_entities_ptr.mesh_key.insert(request.entityId, ecs::Mesh_key{meshID});
    // 1. Prüfen ob die Textur wirklich fertig auf der GPU liegt


    if (!TextureManager::isTextureReady(request.texture_handle)) {
        std::cerr << "Texture handle " << request.texture_handle << " not ready for entity "
                  << request.entityId << "\n";
        return;
    }

    world_entities_ptr.texture_handle.insert(request.entityId, ecs::Texture_Handle{request.texture_handle});
    // Textur ist jetzt fertig -> finale IDs in ECS reinschreiben
    int finalTexID = TextureManager::getTextureIDFromHandle(request.texture_handle);
    int baseLayer = TextureManager::getBaseLayerFromHandle(request.texture_handle);
    int frameCount = TextureManager::getFrameCountFromHandle(request.texture_handle);

    world_entities_ptr.textures.insert(
        request.entityId,
        TextureComponent{
            baseLayer,
            0,
            frameCount
        }
    );

    world_entities_ptr.animations.insert(
        request.entityId,
        request.animation_set
    );

    world_entities_ptr.animation_states.insert(request.entityId,
                                               ecs::AnimationStateComponent{
                                                "idle", 0
                                            }
    );
    //Todo Animationstant
    TextureManager::setMeshForTexture(finalTexID, meshID);
}

GpuLoadRequest Entity_Loader::loadEntity(LoadRequest request, World_Entities &world_entities_ptr) {
       LoadResult result = loadCpuEntity(request);
       if (!result.errorMsg.empty()) {
           std::cerr << "Entity " << request.entityId << " could not be loaded: "
                     << result.errorMsg << "\n";
       }
       GpuLoadRequest gpuRequest = insertCPUData(result, world_entities_ptr);
        return gpuRequest;
}

void Entity_Loader::loadWholeEntity(LoadRequest request, World_Entities &world_entities) {
    LoadResult result = loadCpuEntity(request);
    if (!result.errorMsg.empty()) {
        std::cerr << "Entity " << request.entityId << " could not be loaded: "
                  << result.errorMsg << "\n";
    }
    GpuLoadRequest gpuRequest = insertCPUData(result, world_entities);
    // WICHTIG: alle pending Uploads erledigen, bevor isTextureReady geprüft wird
    TextureManager::processPendingUploads();
    loadGpuEntity(gpuRequest, world_entities);
}


