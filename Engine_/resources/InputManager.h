//
// Created by Konstantin on 22.11.2025.
//

#ifndef GAME_ENVIROMENT_INPUTMANAGER_H
#define GAME_ENVIROMENT_INPUTMANAGER_H
#include <vector>
#include <array>
#include <mutex>

#include "../render/Window.h"
#include <resources/EcsComponents.h>


enum class KeyBord {
    FORWARD  = GLFW_KEY_W,
    BACKWARD = GLFW_KEY_S,
    LEFT     = GLFW_KEY_A,
    RIGHT    = GLFW_KEY_D,
    JUMP     = GLFW_KEY_SPACE,
    SPRINT   = GLFW_KEY_LEFT_SHIFT,
    CROUCH   = GLFW_KEY_LEFT_CONTROL,
    ABILITY01 = GLFW_KEY_K
};

enum class GamePad {
    JUMP      = GLFW_GAMEPAD_BUTTON_B,
    SPRINT    = GLFW_GAMEPAD_BUTTON_RIGHT_BUMPER,
    CROUCH    = GLFW_GAMEPAD_BUTTON_CIRCLE,
    ABILITY01 = GLFW_GAMEPAD_BUTTON_LEFT_THUMB,
    DASH      = GLFW_GAMEPAD_BUTTON_LEFT_BUMPER
};

class InputManager {
public:
    explicit InputManager(Window &window);

    void pollFromMainThread(); // GLFW-Calls → nur vom Haupt-Thread aufrufen
    void processInput();       // Trigger-Berechnung → Update-Thread

    // Tastatur
    bool isKeyPressed(int keycode);  // steigende Flanke (einmalig pro Drücken)
    bool isKeyReleased(int keycode); // fallende Flanke
    bool isKeyHeld(int keycode);     // solange gedrückt

    // Maustasten (gleiches Raw→Trigger-Muster wie die Tastatur: GLFW-Abfrage nur im
    // Main-Thread, Flankenauswertung im Update-Thread).
    bool isMouseButtonPressed(int button); // steigende Flanke
    bool isMouseButtonHeld(int button);    // solange gedrückt

    // Gamepad
    [[nodiscard]] bool hasGamepad() const { return gamepadConnected; }
    bool isGamepadButtonPressed(int button);
    bool isGamepadButtonReleased(int button);
    bool isGamepadButtonHeld(int button);
    float getGamepadAxis(int axis) const;

    // Kombiniert (Keyboard + Gamepad)
    bool inputTriggered(int keyboardKey, int gamepadButton);
    bool inputJumpTriggered();
    bool inputSprintTriggered();
    bool inputAbility01Triggered();

    // Richtung
    glm::vec2 getDirectionalInput();

    // Anzahl aktuell gedrückter Tasten / Buttons
    int getPressedKeyCount() const;
    int getPressedButtonCount() const;

    glm::vec2 getLeftStickDirection() const;
    glm::vec2 getRightStickDirection() const;
    glm::vec2 getMouseDelta() const;
    void resetMouseDelta(); // re-baseline mouse (call after toggling cursor mode)

    bool inputJumpHeld();
    bool inputJumpRelease();
    bool inputAbility02Triggered();
    bool inputDashTriggered();

private:
    Window &window;

    static constexpr int KEY_COUNT           = 512;
    static constexpr int MOUSE_BUTTON_COUNT  = GLFW_MOUSE_BUTTON_LAST + 1;
    static constexpr int GAMEPAD_BUTTON_COUNT = GLFW_GAMEPAD_BUTTON_LAST + 1;
    static constexpr int GAMEPAD_AXIS_COUNT   = GLFW_GAMEPAD_AXIS_LAST + 1;

    std::mutex inputMutex;

    std::vector<bool> keyDownRaw      = std::vector<bool>(KEY_COUNT, false);
    std::vector<bool> keyDown         = std::vector<bool>(KEY_COUNT, false);
    std::vector<bool> keyDownLastFrame = std::vector<bool>(KEY_COUNT, false);
    std::vector<bool> keyTrigger      = std::vector<bool>(KEY_COUNT, false);

    std::vector<bool> mouseDownRaw       = std::vector<bool>(MOUSE_BUTTON_COUNT, false);
    std::vector<bool> mouseDown          = std::vector<bool>(MOUSE_BUTTON_COUNT, false);
    std::vector<bool> mouseDownLastFrame = std::vector<bool>(MOUSE_BUTTON_COUNT, false);
    std::vector<bool> mouseTrigger       = std::vector<bool>(MOUSE_BUTTON_COUNT, false);

    glm::vec2 lastResolvedDirection{0.0f, 0.0f};

    bool gamepadConnected{false};
    bool lastConnectedGamepad{false};
    int  disconnectedFrames{0};
    std::array<unsigned char, GAMEPAD_BUTTON_COUNT> gamepadButtonsRaw{};
    std::array<unsigned char, GAMEPAD_BUTTON_COUNT> gamepadButtons{};
    std::array<unsigned char, GAMEPAD_BUTTON_COUNT> gamepadButtonsLastFrame{};
    std::array<unsigned char, GAMEPAD_BUTTON_COUNT> gamepadButtonsTriggered{};
    std::array<float, GAMEPAD_AXIS_COUNT> gamepadAxes{};

    static constexpr float TRIGGER_THRESHOLD = 0.0f; // -1=los, +1=voll
    float triggerLeftLast       = -1.0f;
    float triggerRightLast      = -1.0f;
    bool  triggerLeftTriggered  = false;
    bool  triggerRightTriggered = false;
    bool  triggerLeftForUpdate  = false;
    bool  triggerRightForUpdate = false;

    void pollGamepad(GLFWwindow *nativeWindow);
    void checkConnected();

    bool f11PrevRaw = false;

    glm::vec2 mousePos{0.0f, 0.0f};
    glm::vec2 mouseDeltaRaw{0.0f, 0.0f};
    glm::vec2 mouseDelta{0.0f, 0.0f};
    bool mouseFirstFrame{true};

};

#endif //GAME_ENVIROMENT_INPUTMANAGER_H