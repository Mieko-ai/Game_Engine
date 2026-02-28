//
// Created by Konstantin on 16.11.2025.
//

#include "EntityLoader.h"

#include "world/WorldBase.h"

#include <iostream>

#include "Resources/TextureManager.h"
#include "Resources/EntityRessourceLoader/ResourceLoader.h"


LoadResult EntityLoader::prepareComponents(LoadRequest request) {

    OptionsheetRessourses options = ResourceLoader{}.loadOptions(request.optionSheet_File);
    StylesheetResourses   style   = ResourceLoader{}.loadStyle(options.styleSheet_file);

    LoadResult loadResult{};
    loadResult.optionsheet_resources = options;
    loadResult.stylesheet_resources = style;
    loadResult.errorMsg ="";


    return loadResult;
}

GpuLoadRequest EntityLoader::commitToWorld(LoadResult result, EcsDatenbank &world_entities_ptr) {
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
    world_entities_ptr.group.insert(id, ecs::Group{result.stylesheet_resources.group});
    world_entities_ptr.colors.insert(id, ecs::Color{result.stylesheet_resources.color});
    world_entities_ptr.useTextures.insert(id, ecs::UseTexture{result.stylesheet_resources.useTexture});
    ecs::Transformation transformation = {
        result.position, result.stylesheet_resources.rotation, result.stylesheet_resources.scale
    };
    world_entities_ptr.transforms.insert(id, transformation);
    world_entities_ptr.colliders.insert(id, result.loadedCollider);
  //  world_entities_ptr.rigidbodies.insert(id, result.loadedRigidbody);
    world_entities_ptr.shader_key.insert(id, ShaderId{result.stylesheet_resources.shaderID});

    //   world.addForce(id, glm::vec3(1000.0f, 0.0f, 1000.0f));

    //         std::cout << "Texture Handle: " << data.stylesheet_resources.texture_handle << "\n";
    GpuLoadRequest request;
    request.entityId = id;
    request.texture_handle = result.stylesheet_resources.texture_handle;
    request.mesh_path = result.stylesheet_resources.meshname;
    request.animation_set = result.stylesheet_resources.animationSet;

    return request;
}


GpuWorldUpdate EntityLoader::uploadToGpu(GpuLoadRequest request) {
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

void EntityLoader::applyGpuResult(const GpuWorldUpdate &update, EcsDatenbank &world_entities_ptr) {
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

GpuLoadRequest EntityLoader::streamEntity(LoadRequest request, EcsDatenbank &world_entities_ptr) {
    LoadResult result = prepareComponents(request);
    if (!result.errorMsg.empty()) {
        std::cerr << "Entity " << request.entityId << " could not be loaded: "
                << result.errorMsg << "\n";
    }
    GpuLoadRequest gpuRequest = commitToWorld(result, world_entities_ptr);
    return gpuRequest;
}

void EntityLoader::loadEntityBlocking(LoadRequest request, EcsDatenbank &world_entities) {
    LoadResult result = prepareComponents(request);
    if (!result.errorMsg.empty()) {
        std::cerr << "Entity " << request.entityId << " could not be loaded: "
                << result.errorMsg << "\n";
    }
    GpuLoadRequest gpuRequest = commitToWorld(result, world_entities);
    // WICHTIG: alle pending Uploads erledigen, bevor isTextureReady geprüft wird
    TextureManager::processPendingUploads();
    GpuWorldUpdate gpuUpdate = uploadToGpu(gpuRequest);
    applyGpuResult(gpuUpdate, world_entities);
}
