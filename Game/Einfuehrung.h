//
// Created by Konstantin on 29.03.2026.
//

#ifndef GAME_ENGINE_EINFÜHRUNG_H
#define GAME_ENGINE_EINFÜHRUNG_H
#include "world/WorldBase.h"


class Einfuehrung : public WorldBase {
public:
    Einfuehrung(Window &window);

    ~Einfuehrung() = default;

    void setUpWorld() override;

    void update(float deltaTime) override;

    void render(double deltaTime) override;

private:
    int logo_video_slot;
    int controllerConnect_video_slot;
    int bestätigen_video_slot;
    bool logoPlayed = false;
    int  aReleaseFrames = 0;
};


#endif //GAME_ENGINE_EINFÜHRUNG_H
