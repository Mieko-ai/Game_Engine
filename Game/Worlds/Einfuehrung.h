//
// Created by Konstantin on 29.03.2026.
//

#ifndef GAME_ENGINE_EINFÜHRUNG_H
#define GAME_ENGINE_EINFÜHRUNG_H
#include "world/WorldBase.h"
#include "Resources/audio/audio.h"


class Einfuehrung : public WorldBase_old {
public:
    Einfuehrung(Window &window);

    ~Einfuehrung() = default;

    void setUpWorld() override;
    void begin(); // spielt Logo-Video sofort ab (vom Main-Thread aus aufrufen)

    void update(float deltaTime) override;

    void render(double deltaTime) override;

private:
    int logo_video_slot;
    int controllerConnect_video_slot;
    int bestätigen_video_slot;
    SoundID bestätigen_sound = INVALID_SOUND_ID;
    int  aReleaseFrames = 0;
    bool playBestätigen = false;
};


#endif //GAME_ENGINE_EINFÜHRUNG_H
