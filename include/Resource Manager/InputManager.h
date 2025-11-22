//
// Created by Konstantin on 22.11.2025.
//

#ifndef GAME_ENVIROMENT_INPUTMANAGER_H
#define GAME_ENVIROMENT_INPUTMANAGER_H
#include <vector>

#include "core/Window.h"


class InputManager {
public:
    explicit InputManager(Window* window);
    void processInput();

    bool isKeyPressed(int keycode); // key triggert + lastfram

    bool isKeyReleased(int keycode); // return state of !keyDown aber last frame true

    bool isKeyHeld(int keycode);    // return state of key down

private:
        Window* window;


    static constexpr int KEY_COUNT = 512;
    std::vector<bool> keyDown = std::vector<bool>(KEY_COUNT, false);
    std::vector<bool> keyDownLastFrame = std::vector<bool>(KEY_COUNT, false);
    std::vector<bool> keyTrigger = std::vector<bool>(KEY_COUNT, false);

};


#endif //GAME_ENVIROMENT_INPUTMANAGER_H
