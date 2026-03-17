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
    ImGUIManager::init(engine.getWindow().getGLFWwindow());
    Loaderloop::init();


    auto *world = new New2DTextWorld(
        engine.getWindow()
    );



    world->setUpWorld();
    engine.configureWorld(world);

    std::this_thread::sleep_for(std::chrono::microseconds(100));


    world->startUpdateLoop();
    engine.renderLoop();


    Loaderloop::shutdown();
    engine.stop();
    return 0;
}
