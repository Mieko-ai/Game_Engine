//
// Created by Konstantin on 22.11.2025.
//

#ifndef GAME_ENVIROMENT_INPUTMANAGER_H
#define GAME_ENVIROMENT_INPUTMANAGER_H
#include <vector>
#include <array>

#include "Render/Window.h"
#include "ecs/EcsDatenbank.h"

enum class KeyBord {
    FORWARD = GLFW_KEY_W,
    BACKWARD = GLFW_KEY_S,
    LEFT = GLFW_KEY_A,
    RIGHT = GLFW_KEY_D,
    JUMP = GLFW_KEY_SPACE,
    SPRINT = GLFW_KEY_LEFT_SHIFT,
    CROUCH = GLFW_KEY_LEFT_CONTROL,
    ABILITY01 = GLFW_KEY_K
};
enum class GamePad {
    JUMP = GLFW_GAMEPAD_BUTTON_B,
    SPRINT = GLFW_GAMEPAD_BUTTON_RIGHT_BUMPER,
    CROUCH = GLFW_GAMEPAD_BUTTON_CIRCLE,
    ABILITY01 = GLFW_GAMEPAD_BUTTON_LEFT_BUMPER

};

class InputManager {
public:
    explicit InputManager(Window &window);


    void processInput();

    bool isKeyPressed(int keycode); // key triggert + lastfram

    bool isKeyReleased(int keycode); // return state of !keyDown aber last frame true

    bool isKeyHeld(int keycode); // return state of key down + lastframe


    glm::vec2 getDirectionalInput();

    bool hasGamepad() const { return gamepadConnected; }

    bool isGamepadButtonPressed(int button);

    bool isGamepadButtonReleased(int button);

    bool isGamepadButtonHeld(int button);

    float getGamepadAxis(int axis) const;

    bool inputTriggered(int keyboardKey, int gamepadButton);

    bool inputJumpTriggered();

    bool inputSprintTriggered();

    bool inputAbility01Triggered();

    [[nodiscard]] bool gamepad_connected() const {
        return gamepadConnected;
    }

    void checkConnected() {
        if (lastConectedGamepad != gamepadConnected) {
            lastConectedGamepad = gamepadConnected;
            std::cout << "Gamepad Connected" << gamepadConnected << std::endl;
        }
    }

private:
    Window &window;


    static constexpr int KEY_COUNT = 512;
    static constexpr int GAMEPAD_BUTTON_COUNT = GLFW_GAMEPAD_BUTTON_LAST + 1;
    static constexpr int GAMEPAD_AXIS_COUNT = GLFW_GAMEPAD_AXIS_LAST + 1;
    std::vector<bool> keyDown = std::vector<bool>(KEY_COUNT, false);
    std::vector<bool> keyDownLastFrame = std::vector<bool>(KEY_COUNT, false);
    std::vector<bool> keyTrigger = std::vector<bool>(KEY_COUNT, false);

    glm::vec2 lastResolvedDirection{0.0f, 0.0f};

    bool gamepadConnected{false};
    bool lastConectedGamepad{false};
    std::array<unsigned char, GAMEPAD_BUTTON_COUNT> gamepadButtons{};
    std::array<unsigned char, GAMEPAD_BUTTON_COUNT> gamepadButtonsLastFrame{};
    std::array<unsigned char, GAMEPAD_BUTTON_COUNT> gamepadButtonsTriggered{};
    std::array<float, GAMEPAD_AXIS_COUNT> gamepadAxes{};

    void pollGamepad(GLFWwindow *nativeWindow);

    glm::vec2 getLeftStickDirection() const;

    glm::vec2 getRightStickDirection() const;
};


#endif //GAME_ENVIROMENT_INPUTMANAGER_H
