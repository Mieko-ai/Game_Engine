//
// Created by Konstantin on 24.12.2025.
//

#include <../Engine_/core/Engine_Game.h>

#include "Worlds/Einfuehrung.h"
#ifdef GAME_DEV_TOOLS
#include "../Engine_/resources/ImGUIManager.h"
#endif
#include "resources/Audio/Audio.h"
#include "Resources/video/Videoplayer.h"
#include "Worlds/testWorlds/flecsSystemTest.h"


int main(int argc, char *argv[]) {

    Engine_Game engine("Game");



    TextureManager::init();
    ShaderLibrary::init();
#ifdef GAME_DEV_TOOLS
    ImGUIManager::init(engine.getWindow().getGLFWwindow());
#endif
    Loaderloop::init();
    Audio::init();

  //  SoundID bgm = audio::load_sound("assets/audio/title_screen.wav");
 //   audio::play_sound(bgm, true);
    Audio::set_master_volume(0.1);

 //   int slot = VideoPlayer::queue({"assets/video/loadingScreen.avi"}, false);

 //   mainSlot = slot;
 //   VideoPlayer::play(slot);

#ifndef NDEBUG
    // Dieser Block existiert NUR im Debug-Modus!
    std::cout << "[DEBUG INFO] Wird im Debug modus ausgeführt";
#endif


    auto *world = new flecsSystemTest(
        engine.getWindow()
    );


    if (world) {
    world->setUpWorld();
    engine.configureWorld(world);








    // VideoPlayer::setOnFinished([world]() {
    //     world->begin();          // Logo sofort starten (Main-Thread, noch während updateAll läuft)
    //     world->startUpdateLoop();
    // }, slot);
    world->startUpdateLoop();
    engine.renderLoop();

    }
    engine.stopWorld();
    VideoPlayer::shutdown();
    Loaderloop::shutdown();
#ifdef GAME_DEV_TOOLS
    ImGUIManager::Shutdown();
#endif
    Audio::Shutdown();
    engine.stop();
    return 0;
}
