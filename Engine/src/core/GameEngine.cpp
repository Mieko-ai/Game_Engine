//
// Created by Konstantin on 24.12.2025.
//

#include "core/GameEngine.h"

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

}

void GameEngine::renderLoop() {
    loop();
}


void GameEngine::stop() {
    currentWorld->stop();
    window.terminate();
}

void GameEngine::loop() {
    double last = glfwGetTime();
    while (!window.shouldClose()) {
        double now = glfwGetTime();
        double deltaTime = now - last; // vergangene Zeit in Sekunden
        last = now;

        window.clear();
        if (currentWorld) {
            currentWorld->render(deltaTime);
        }

        VideoPlayer::update((float) (deltaTime)); //Todo passenden ort für Videoplayer update finden
        VideoPlayer::render(); //Todo passenden ort für videoplayer finden
        ImGUIManager::UpdateRenderFrame();
        window.swapBuffers();
        glfwPollEvents();

    }
}




