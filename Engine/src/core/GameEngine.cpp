//
// Created by Konstantin on 24.12.2025.
//

#include "core/GameEngine.h"
#include <thread>

#include "Resources/ImGUIManager.h"
#include "Resources/TextureManager.h"
#include "Resources/ShaderLibary.h"
#include "Resources/video/Videoplayer.h"


GameEngine::GameEngine(std::string windowName) : window(1000, 700, windowName){
    window.init();
}

void GameEngine::configureWorld(WorldBase *world_base) {
    if (!window.getGLFWwindow()) return;



    // Deine ECS/Daten
    //



    // (Optional) z. B. Tiefentest aktivieren, falls dein Shader/Draw das braucht
    glEnable(GL_DEPTH_TEST);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); // Standard für nicht-premultiplied Alpha
    glEnable(GL_BLEND);


    glDepthFunc(GL_LESS);
    glDisable(GL_CULL_FACE);

    glEnable(GL_STENCIL_TEST);
    glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);

    currentWorld = world_base; // Ownership übertragen
    ecs_datenbank = &currentWorld->get_EcsDatenbank();  // Adresse speichern
    currentWorld->setWorldChangeCallback([this](WorldBase *next) {
        handleWorldChange(next);
    });

}

void GameEngine::renderLoop() {
    loop();
}


GameEngine::~GameEngine() {
    if (currentWorld) {
        currentWorld->stop();
        delete currentWorld;
        currentWorld = nullptr;
    }
}

void GameEngine::stopWorld() {
    std::lock_guard<std::mutex> lock(worldMutex);
    if (currentWorld) {
        currentWorld->stop();
    }
}

void GameEngine::stop() {
    window.terminate();
}

void GameEngine::handleWorldChange(WorldBase *world_base) {
    int slot = mainSlot;
    VideoPlayer::setLoop(true, slot);
    VideoPlayer::play(slot);

    WorldBase* oldWorld;
    {
        std::lock_guard<std::mutex> lock(worldMutex);
        oldWorld = currentWorld;
        currentWorld = nullptr; // sofort → Render-Thread zeigt nur noch Video
    }
    oldWorld->requestStop(); // Signal senden nachdem Pointer gesichert

    std::thread([this, oldWorld, world_base, slot]() {
        oldWorld->waitForStop(); // warten bis Update-Thread fertig
        delete oldWorld;

        world_base->setUpWorld(); // Laden ohne Mutex → Video spielt weiter
        world_base->setWorldChangeCallback([this](WorldBase *next) {
            handleWorldChange(next);
        });

        // Video nach aktuellem Loop beenden, dann erst Welt einblenden
        VideoPlayer::setLoop(false, slot);
        VideoPlayer::setOnFinished([this, world_base]() {
            {
                std::lock_guard<std::mutex> lock(worldMutex);
                currentWorld = world_base; // erst jetzt sichtbar
            }
            currentWorld->startUpdateLoop();
        }, slot);
    }).detach();
}

void GameEngine::loop() {
    double last = glfwGetTime();
    while (!window.shouldClose()) {
        double now = glfwGetTime();
        double deltaTime = now - last; // vergangene Zeit in Sekunden
        last = now;

        glfwPollEvents();
        window.clear();
        VideoPlayer::updateAll(static_cast<float>(deltaTime));
        {
            std::lock_guard<std::mutex> lock(worldMutex);
            if (currentWorld) {
                currentWorld->render(deltaTime);
            }
        }
        VideoPlayer::renderAll();
     //   ImGUIManager::UpdateRenderFrame();
        window.swapBuffers();

    }
}




