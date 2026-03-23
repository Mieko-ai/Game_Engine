//
// Created by Konstantin on 24.12.2025.
//

#include <core/GameEngine.h>

#include "New2DTextWorld.h"
#include "Resources/ImGUIManager.h"
#include "Resources/audio/audio.h"
#include "Resources/video/Videoplayer.h"

int main(int argc, char *argv[]) {

    GameEngine engine("Game");


    TextureManager::init();
    ShaderLibrary::init();
    ImGUIManager::init(engine.getWindow().getGLFWwindow());
    Loaderloop::init();


    audio::init();




    auto *world = new New2DTextWorld(
        engine.getWindow()
    );



    world->setUpWorld();
    engine.configureWorld(world);

    std::this_thread::sleep_for(std::chrono::microseconds(100));



    SoundID bgm = audio::load_sound("assets/audio/title_screen.wav");
    printf("load_sound ID: %u (INVALID=%u)\n", bgm, INVALID_SOUND_ID);

  //  bool played = audio::play_sound(bgm, true);
  //  printf("play_sound: %s\n", played ? "OK" : "FEHLER");
    VideoPlayer::queue({"assets/video/helloFFmpeg.av1"}, false);
 //   VideoPlayer::play();

    world->startUpdateLoop();
    engine.renderLoop();


    VideoPlayer::shutdown();
    world->stop();
    Loaderloop::shutdown();
    ImGUIManager::Shutdown();
    audio::Shutdown();
    delete world;
    engine.stop();
    return 0;
}
