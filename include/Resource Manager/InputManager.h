//
// Created by Konstantin on 22.11.2025.
//

#ifndef GAME_ENVIROMENT_INPUTMANAGER_H
#define GAME_ENVIROMENT_INPUTMANAGER_H
#include <vector>

#include "core/Window.h"
#include "ecs/World_Entities.h"

enum class key {
    FORWARD = GLFW_KEY_W,
    BACKWARD = GLFW_KEY_S,
    LEFT = GLFW_KEY_A,
    RIGHT = GLFW_KEY_D,
    JUMP = GLFW_KEY_SPACE,
    SPRINT = GLFW_KEY_LEFT_SHIFT,
    CROUCH = GLFW_KEY_LEFT_CONTROL,

};
class InputManager {
public:
        explicit InputManager(Window *window);


    void processInput();

    bool isKeyPressed(int keycode); // key triggert + lastfram

    bool isKeyReleased(int keycode); // return state of !keyDown aber last frame true

    bool isKeyHeld(int keycode);    // return state of key down + lastframe


    glm::vec2 getDirectionalInput();

private:
        Window* window;


    static constexpr int KEY_COUNT = 512;
    std::vector<bool> keyDown = std::vector<bool>(KEY_COUNT, false);
    std::vector<bool> keyDownLastFrame = std::vector<bool>(KEY_COUNT, false);
    std::vector<bool> keyTrigger = std::vector<bool>(KEY_COUNT, false);

    glm::vec2 lastResolvedDirection{0.0f, 0.0f};

};


#endif //GAME_ENVIROMENT_INPUTMANAGER_H
