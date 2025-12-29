//
// Created by Konstantin on 16.11.2025.
//

#include "EntityLoader.h"

#include "world/WorldBase.h"

#include <iostream>

#include "Resources/TextureManager.h"


LoadResult EntityLoader::loadCpuEntity(LoadRequest request) {
    LoadResult loadResult{};
    loadResult.entityId = request.entityId;
    loadResult.position = request.position;

    // Style + Komponenten aufbauen
    // (du hattest try/catch auskommentiert -> ich lass defensiv drin)
    StylesheetResourses tempSheetRessources;
    try {
        loadResult.loadedResources = CreateEntity::createEntityFromStyle(request.path);
    } catch (const std::exception &e) {
        loadResult.errorMsg =
                std::string("Fehler beim Erstellen der Entity aus '") +
                request.path + "': " + e.what();
    }


    //Todo Collider und Rigidbody von default entfernen
    //Collider / Rigidbody Default setzen
    CollisionDetector collider{LAYER_ENTITY, LAYER_WALL, ColliderType::Hitbox};
    Box box{
        loadResult.loadedResources.scale,
        glm::vec3(0.0f)
    };
    collider.boxes.push_back(box);
    loadResult.loadedCollider = collider;
    loadResult.loadedRigidbody = Rigidbody::Static();

    // TODO: Hier später Meshdaten/Texture usw. vorbereiten,
    loadResult.errorMsg ="";
    return loadResult;
}

GpuLoadRequest EntityLoader::insertCPUDataAndGetGPUrequest(LoadResult result, EcsDatenbank &world_entities_ptr) {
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
  //  world_entities_ptr.rigidbodies.insert(id, result.loadedRigidbody);
    world_entities_ptr.shader_key.insert(id, ShaderId{result.loadedResources.shaderID});

    //   world.addForce(id, glm::vec3(1000.0f, 0.0f, 1000.0f));

    //         std::cout << "Texture Handle: " << data.loadedResources.texture_handle << "\n";
    GpuLoadRequest request;
    request.entityId = id;
    request.texture_handle = result.loadedResources.texture_handle;
    request.mesh_path = result.loadedResources.meshname;
    request.animation_set = result.loadedResources.animationSet;

    return request;
}


GpuWorldUpdate EntityLoader::loadGpuEntity(GpuLoadRequest request) {
    GpuWorldUpdate update{request.entityId};
    update.animationSet = request.animation_set;

    if (!request.valid) {
        update.errorMsg = request.errorMsg;
        return update;
    }

    TextureManager::processPendingUploads();

    update.meshId = MeshLibrary::getOrCreateID(request.mesh_path);

    if (!TextureManager::isTextureReady(request.texture_handle)) {
        update.errorMsg = "Texture handle " + std::to_string(request.texture_handle) +
                          " not ready for entity " + std::to_string(request.entityId);
        return update;
    }

    update.textureHandle = request.texture_handle;
    update.baseLayer = TextureManager::getBaseLayerFromHandle(request.texture_handle);
    update.frameCount = TextureManager::getFrameCountFromHandle(request.texture_handle);
    update.valid = true;

    const int finalTexID = TextureManager::getTextureIDFromHandle(request.texture_handle);
    TextureManager::setMeshForTexture(finalTexID, update.meshId);

    return update;
}

void EntityLoader::applyGpuUpdate(const GpuWorldUpdate &update, EcsDatenbank &world_entities_ptr) {
    if (!update.valid) {
        std::cerr << "Skipping GPU apply for entity " << update.entityId
                << " because of GPU stage error: " << update.errorMsg << "\n";
        return;
    }

    if (!world_entities_ptr.entityManager.isAlive(update.entityId)) {
        std::cerr << "GPU update references dead entity " << update.entityId
                << "; skipping to avoid inserting components for an invalid id.\n";
        return;
    }

    world_entities_ptr.mesh_key.insert(update.entityId, ecs::Mesh_key{update.meshId});
    world_entities_ptr.texture_handle.insert(update.entityId, ecs::Texture_Handle{update.textureHandle});

    world_entities_ptr.textures.insert(
        update.entityId,
        TextureComponent{
            update.baseLayer,
            0,
            update.frameCount
        }
    );

    const bool hasAnimations = !update.animationSet.clips.empty()
                               && !update.animationSet.defaultClipName.empty();

    if (hasAnimations) {
        world_entities_ptr.animations.insert(
            update.entityId,
            update.animationSet
        );

        world_entities_ptr.animation_states.insert(update.entityId,
                                                   ecs::AnimationStateComponent{
                                                       update.animationSet.defaultClipName, 0
                                                   }
        );
    }
}

GpuLoadRequest EntityLoader::loadEntity(LoadRequest request, EcsDatenbank &world_entities_ptr) {
    LoadResult result = loadCpuEntity(request);
    if (!result.errorMsg.empty()) {
        std::cerr << "Entity " << request.entityId << " could not be loaded: "
                << result.errorMsg << "\n";
    }
    GpuLoadRequest gpuRequest = insertCPUDataAndGetGPUrequest(result, world_entities_ptr);
    return gpuRequest;
}

void EntityLoader::loadWholeEntity(LoadRequest request, EcsDatenbank &world_entities) {
    LoadResult result = loadCpuEntity(request);
    if (!result.errorMsg.empty()) {
        std::cerr << "Entity " << request.entityId << " could not be loaded: "
                << result.errorMsg << "\n";
    }
    GpuLoadRequest gpuRequest = insertCPUDataAndGetGPUrequest(result, world_entities);
    // WICHTIG: alle pending Uploads erledigen, bevor isTextureReady geprüft wird
    TextureManager::processPendingUploads();
    GpuWorldUpdate gpuUpdate = loadGpuEntity(gpuRequest);
    applyGpuUpdate(gpuUpdate, world_entities);
}
