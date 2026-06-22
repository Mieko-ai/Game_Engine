//
// Created by Konstantin on 18.05.2026.
//

#include "WorldBase.h"

#include "render/GpuUploader.h"


WorldBase::WorldBase(Window &window) : ecs_datenbank(), window(window), inputManager(window){
    }


void WorldBase::startUpdateLoop() {
    updateLoop = std::make_unique<GameLoop>(this);
    updateLoop->start();
}


void WorldBase::setUpWorld() {
    camera = Camera(glm::vec3(0, 0, 20));
    glfwSetInputMode(window.getGLFWwindow(), GLFW_CURSOR, GLFW_CURSOR_DISABLED);
    addPlugin(std::make_unique<update::ecs_rendersnapshot>(renderSnapShot));
    Loaderloop::setBlockLib(&blockLib_);
}


WorldBase::~WorldBase() {
    if (updateLoop) {
        updateLoop->stop();
        updateLoop.reset();
    }
}

void WorldBase::requestStop() {
    if (updateLoop) updateLoop->requestStop();
}

void WorldBase::waitForStop() {
    if (updateLoop) updateLoop->waitForStop();
}

void WorldBase::stop() {
    requestStop();
    waitForStop();
}

void WorldBase::forceLoad() {
    Loaderloop::waitUntilDone();
    Loaderloop::take_ready_cpu(readyCpuResults_);
    chunkManager_.commitChunkResults(readyCpuResults_);
    for (const auto& data : readyCpuResults_) {
        if (data.chunkResult.has_value()) continue;
        EntityLoader loader;
        loader.commitToWorld(data, world);
    }
    readyCpuResults_.clear();
}

void WorldBase::updateLoader() {
    Loaderloop::take_ready_cpu(readyCpuResults_);
    chunkManager_.commitChunkResults(readyCpuResults_);
    for (const auto& data : readyCpuResults_) {
        if (data.chunkResult.has_value()) continue;
        EntityLoader loader;
        loader.commitToWorld(data, world);
    }
    readyCpuResults_.clear();
    chunkManager_.checkDirtyChunks(globalLodLevel_);
}

void WorldBase::onUpdate(float deltaTime) {

}

void WorldBase::onRender(double deltaTime) {

}

void WorldBase::manageUpdate(float deltaTime) {
    inputManager.processInput();
    camera.update(deltaTime, inputManager, ecs_datenbank);
    world.progress(deltaTime);
    updateLoader();
}

void WorldBase::manageRender(double deltaTime) {
    inputManager.pollFromMainThread();
    render::flushGpuUploads();
    RenderSnapshot snap = renderSnapShot.getSnapshot();
    renderDrawEntitiesObjekt.draw(snap, camera, window);
    chunkManager_.drawChunks(camera, window, blockLib_);
}




void WorldBase::addPlugin(std::unique_ptr<ME_Plugin> plugin) {
    plugin->onRegister(world);
    plugins.push_back(std::move(plugin));
}

