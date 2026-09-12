//
// Created by Konstantin on 18.05.2026.
//

#include "WorldBase.h"

#include "../loading/Loaderloop.h"
#include "loading/EntityLoader.h"

#include <cmath>
#include <iostream>

#include "ecs/ecs_gravity.h"
#include "ecs/ecs_movement.h"
#include "ecs/ecs_collisionSystem.h"
#include "ecs/ecs_solid_collision.h"
#include "render/GpuUploader.h"
#include "resources/ComponentBindings.h"


WorldBase::WorldBase(Window &window) : window(window), inputManager(window){
    }


void WorldBase::startUpdateLoop() {
    updateLoop = std::make_unique<GameLoop>(this);
    updateLoop->start();
}


void WorldBase::setUpWorld() {
    // JSON-Key -> Component. Muss vor dem ersten Ladevorgang stehen: ab dann
    // lesen die Lade-Worker die Binding-Liste (siehe ComponentRegistry.h).
    ComponentBindings::registerAll(world);

    camera = Camera(glm::vec3(0, 0, 20));

    glfwSetInputMode(window.getGLFWwindow(), GLFW_CURSOR, GLFW_CURSOR_DISABLED);

    // Reihenfolge = Ausführungsreihenfolge (OnUpdate): Gravity → Kollisions-
    // erkennung (+ Block-Auflösung) → solide Auflösung → Bewegung → Snapshot.
    addPlugin(std::make_unique<ecs_gravity>());
    addPlugin(std::make_unique<ecs_collisionSystem>());          // nur Detection
    addPlugin(std::make_unique<ecs_solid_collision>(collisionChunks_)); // Auflösung (Entity + Terrain)
    addPlugin(std::make_unique<ecs_movement>());
    addPlugin(std::make_unique<update::ecs_rendersnapshot>(renderSnapShot));

    // Skybox laden (GL-Thread). Quelle aktuell aus skybox.json; später code-generiert.
    JsonSkyboxSource skySrc("assets/MiekoEngine/skybox/skybox.json");
    skybox_.init(skySrc);
#ifndef NDEBUG
    // Startet den REST-Server (Standard-Port: 27750)
    // C++
    world.import<flecs::stats>();
    world.set<flecs::Rest>({});


    // 1. Zuerst GLM-Typen EINMALIG registrieren
    world.component<glm::vec3>()
        .member<float>("x")
        .member<float>("y")
        .member<float>("z");

    world.component<glm::quat>()
        .member<float>("w")
        .member<float>("x")
        .member<float>("y")
        .member<float>("z");

    // 2. Jetzt Transformation OHNE offsetof registrieren
    world.component<Transformation>()
        .member<glm::vec3>("position")
        .member<glm::quat>("rotation")
        .member<glm::vec3>("scale");

    world.component<Rigidbody>()
        .member<float>("mass")
        .member<float>("invMass")
        .member<float>("linearDamping")
        .member<bool>("useGravity")
        .member<glm::vec3>("velocity")
        .member<glm::vec3>("forceAccum")
        .member<glm::vec3>("movement")
        .member<bool>("isGrounded");

    // Explorer-Link im Terminal anzeigen
    std::cout << "Flecs Explorer: https://flecs.dev/explorer?host=localhost:27750" << std::endl;
    std::cout << "\033]8;;https://flecs.dev/explorer?host=localhost:27750\033\\Flecs Explorer öffnen\033]8;;\033\\" << std::endl;
#endif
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
    consumeChunkResults(readyCpuResults_); // Terrain-Hook (Chunk-Commit) VOR Entities
    for (const auto& data : readyCpuResults_) {
        if (data.chunkResult.has_value()) continue;
        EntityLoader loader;
        loader.commitToWorld(data, world);
    }
    readyCpuResults_.clear();
}

void WorldBase::updateLoader() {
    Loaderloop::take_ready_cpu(readyCpuResults_);
    consumeChunkResults(readyCpuResults_); // Terrain-Hook (Chunk-Commit) VOR Entities
    for (const auto& data : readyCpuResults_) {
        if (data.chunkResult.has_value()) continue;
        EntityLoader loader;
        loader.commitToWorld(data, world);
    }
    readyCpuResults_.clear();
}

void WorldBase::onUpdate(float deltaTime) {

}

void WorldBase::onRender(double deltaTime) {

}

void WorldBase::reload() {
    // Default: nichts — die Kernklasse kennt kein Terrain. TerrainWorld
    // re-mesht alle Chunks; Welten mit eigener Szene überschreiben weiter.
}

void WorldBase::manageUpdate(float deltaTime) {
    inputManager.processInput();

    // R: reload — regenerate all chunk meshes / reload the chunk scene.
    if (inputManager.isKeyPressed(GLFW_KEY_R))
        reload();

    // Camera only reacts to input while the mouse is captured (toggle with X).
    camera.setMovable(!mouseFree_.load(std::memory_order_relaxed));
    camera.update(deltaTime, inputManager);

    onUpdate(deltaTime);
    world.progress(deltaTime);
    updateLoader();

    // Terrain-Hook: Streaming/LOD/Unload — NACH Kamera-Update (liest Position)
    // und NACH updateLoader (Commits desselben Ticks).
    updateTerrain(deltaTime);
}


void WorldBase::manageRender(double deltaTime) {
    inputManager.pollFromMainThread();

    // X: toggle mouse capture / camera control. GLFW cursor calls must run on the
    // main (render) thread, so the edge is detected here.
    GLFWwindow* glfwWin = window.getGLFWwindow();
    bool xNow = glfwGetKey(glfwWin, GLFW_KEY_X) == GLFW_PRESS;
    if (xNow && !xPrevRaw_) {
        bool free = !mouseFree_.load(std::memory_order_relaxed);
        mouseFree_.store(free, std::memory_order_relaxed);
        glfwSetInputMode(glfwWin, GLFW_CURSOR,
                         free ? GLFW_CURSOR_NORMAL : GLFW_CURSOR_DISABLED);
        inputManager.resetMouseDelta(); // avoid a camera jump on re-capture
    }
    xPrevRaw_ = xNow;

    RenderSnapshot snap = renderSnapShot.getSnapshot();
    const render::FogParams fog = currentFog(); // Terrain-Hook (Default: kein Nebel)
    // Skybox zuerst (Depth-Write aus) → Entities/Chunks zeichnen darüber.
    skybox_.draw(camera.GetViewMatrixFromSnapshot(), window.getProjektion());
    renderDrawEntitiesObjekt.draw(snap, camera, window, fog);

    render::flushGpuUploads();
    // Terrain-Hook: drawstats, GPU-Uploads, Chunk-Draw. (flushGpuUploads liegt
    // damit hinter dem Entity-Draw — unkritisch: es lädt nur Chunk-Meshes, die
    // erst im folgenden Chunk-Draw gebraucht werden.)
    renderTerrain();
}





void WorldBase::addPlugin(std::unique_ptr<ME_Plugin> plugin) {
    plugin->onRegister(world);
    plugins.push_back(std::move(plugin));
}
