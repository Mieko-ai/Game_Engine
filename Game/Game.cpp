//
// Created by Konstantin on 24.12.2025.
//

#include <core/GameEngine.h>

#include "New2DTextWorld.h"
#include "Resources/ImGUIManager.h"
#include "Resources/audio/audio.h"


int main(int argc, char *argv[]) {

    GameEngine engine("Game");


    TextureManager::init();
    ShaderLibrary::init();
    ImGUIManager::Init(engine.getWindow().getGLFWwindow());
    bool ok = audio::init();
    printf("audio init: %s\n", ok ? "OK" : "FEHLER");

    SoundID bgm = audio::load_sound("assets/audio/0012.wav");
    printf("load_sound ID: %u (INVALID=%u)\n", bgm, INVALID_SOUND_ID);

    bool played = audio::play_sound(bgm, true);
    printf("play_sound: %s\n", played ? "OK" : "FEHLER");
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
