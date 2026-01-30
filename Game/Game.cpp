//
// Created by Konstantin on 24.12.2025.
//

#include <core/GameEngine.h>

#include "New2DTextWorld.h"
#include "Resources/ImGUIManager.h"


int main(int argc, char *argv[]) {

    GameEngine engine("Game");


    TextureManager::init();
    ShaderLibrary::init();
    ImGUIManager::Init(engine.getWindow().getGLFWwindow());

    auto *world = new New2DTextWorld(
        engine.getWindow()
    );



    world->setUpWorld();
    engine.setUp(world);

    std::this_thread::sleep_for(std::chrono::microseconds(100));


    world->startUpdateLoop();
    engine.renderLoop();

    engine.stop();
    return 0;
}
