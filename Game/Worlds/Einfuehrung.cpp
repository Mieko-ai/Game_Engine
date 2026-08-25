#include "Einfuehrung.h"
#include "../../trash/New2DWorld.h"
//
// Created by Konstantin on 29.03.2026.
//

#include "Resources/video/Videoplayer.h"

Einfuehrung::Einfuehrung(Window &window) : WorldBase_old(window) {
}

void Einfuehrung::setUpWorld() {
    WorldBase_old::setUpWorld();
    bestätigen_sound = audio::load_sound("assets/audio/minecraft_click.mp3");
    logo_video_slot = VideoPlayer::queue({"assets/video/Mieko-Intro.av1"});
    controllerConnect_video_slot = VideoPlayer::queue({"assets/video/ControllerConnect.avi"}, true);
    bestätigen_video_slot = VideoPlayer::queue({"assets/video/02.mov"});
    VideoPlayer::setOnFinished([this]() {
        VideoPlayer::play(controllerConnect_video_slot);
        playBestätigen = true;
    }, logo_video_slot);
    VideoPlayer::setOnFinished([this]() {
        VideoPlayer::stop(logo_video_slot);
        VideoPlayer::stop(controllerConnect_video_slot);
        VideoPlayer::stop(bestätigen_video_slot);
        if (onWorldChange) {
            onWorldChange(new New2DWorld(window));
        }
    }, bestätigen_video_slot);
}

void Einfuehrung::begin() {
    VideoPlayer::play(logo_video_slot);
}

void Einfuehrung::update(float deltaTime) {
    inputManager.processInput();
    WorldBase_old::update(deltaTime);

    if (playBestätigen) {
        if (inputManager.isGamepadButtonHeld(GLFW_GAMEPAD_BUTTON_A)) {
            aReleaseFrames = 0;
            if (!VideoPlayer::isPlaying(bestätigen_video_slot)) {
                VideoPlayer::play(bestätigen_video_slot);
                audio::play_sound(bestätigen_sound);
            }
        } else {
            aReleaseFrames++;
            if (aReleaseFrames >= 5 && VideoPlayer::isPlaying(bestätigen_video_slot)) {
                VideoPlayer::reset(bestätigen_video_slot);
                aReleaseFrames = 0;
            }
        }
    }
}

void Einfuehrung::render(double deltaTime) {
    WorldBase_old::render(deltaTime);
}
