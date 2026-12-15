//
// Created by Konstantin on 24.12.2025.
//

#include "Engine_Game.h"
#include <thread>

#ifdef GAME_DEV_TOOLS
#include "../resources/ImGUIManager.h"
#endif
#include "../resources/TexturLibary/TextureManager.h"
#include "../resources/ShaderLibary/ShaderLibary.h"
#include "resources/Video/VideoPlayer.h"


Engine_Game::Engine_Game(std::string windowName) : window(1000, 700, windowName){
    window.init();
}

void Engine_Game::configureWorld(WorldBase *world_base) {
    if (!window.getGLFWwindow()) return;

    glEnable(GL_DEPTH_TEST);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glEnable(GL_BLEND);

    glDepthFunc(GL_LESS);
    glDisable(GL_CULL_FACE);

    glEnable(GL_STENCIL_TEST);
    glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);

    currentWorld = world_base;
    currentWorld->setWorldChangeCallback([this](WorldBase *next) {
        handleWorldChange(next);
    });

}

void Engine_Game::renderLoop() {
    loop();
}


Engine_Game::~Engine_Game() {
    if (currentWorld) {
        currentWorld->stop();
        delete currentWorld;
        currentWorld = nullptr;
    }
}

void Engine_Game::stopWorld() {
    std::lock_guard<std::mutex> lock(worldMutex);
    if (currentWorld) {
        currentWorld->stop();
    }
}

void Engine_Game::stop() {
    window.terminate();
}

void Engine_Game::handleWorldChange(WorldBase *world_base) {
    int slot = mainSlot;
    VideoPlayer::setLoop(true, slot);
    VideoPlayer::play(slot);

    WorldBase* oldWorld;
    {
        std::lock_guard<std::mutex> lock(worldMutex);
        oldWorld = currentWorld;
        currentWorld = nullptr;
    }
    oldWorld->requestStop();

    std::thread([this, oldWorld, world_base, slot]() {
        oldWorld->waitForStop();
        delete oldWorld;

        world_base->setUpWorld();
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

void Engine_Game::loop() {
    double last = glfwGetTime();
    while (!window.shouldClose()) {
        double now = glfwGetTime();
        double deltaTime = now - last; // vergangene Zeit in Sekunden
        last = now;

        glfwPollEvents();
        VideoPlayer::updateAll(static_cast<float>(deltaTime));
        {
            std::lock_guard<std::mutex> lock(worldMutex);
            if (currentWorld) {
                // Szene-Pass: beginScene bindet Ziel (Reverse-Z-FBO oder Default-FB)
                // und cleart; endScene blittet die Szene zurück (nur Reverse-Z) und
                // stellt den Standard-Tiefenzustand für die Overlays wieder her.
                window.beginScene();
                currentWorld->manageRender(deltaTime);
                window.endScene();
            } else {
                window.clear(); // ohne Welt: Default-FB für die Overlays leeren
            }
        }
        VideoPlayer::renderAll();
#ifdef GAME_DEV_TOOLS
        ImGUIManager::UpdateRenderFrame();
#endif
        window.swapBuffers();

    }
}




