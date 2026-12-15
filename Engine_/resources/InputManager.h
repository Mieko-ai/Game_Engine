//
// Created by Konstantin on 22.11.2025.
//

#ifndef GAME_ENVIROMENT_INPUTMANAGER_H
#define GAME_ENVIROMENT_INPUTMANAGER_H
#include <vector>
#include <array>
#include <mutex>
#include <cstddef>
#include <cstdint>
#include <string>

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

// Spielaktionen werden von den konkreten Geräten getrennt. Eine Aktion kann
// mehrere Bindings haben, z. B. Maus-Links ODER Gamepad-X für Attack.
enum class InputAction : std::uint8_t {
    MoveForward,
    MoveBackward,
    MoveLeft,
    MoveRight,
    MoveUp,
    MoveDown,
    Jump,
    Attack,
    Interact,
    Sprint,
    Crouch,
    Ability01,
    Ability02,
    Dash,
    Count
};

enum class InputDevice : std::uint8_t {
    Keyboard,
    Mouse,
    GamepadButton,
    GamepadAxis
};

struct InputBinding {
    InputDevice device{InputDevice::Keyboard};
    int control{GLFW_KEY_UNKNOWN};
    // Für Gamepad-Achsen wird die Bindung aktiv, sobald der Wert größer ist.
    float threshold{0.0f};
};

// Kameraachsen lassen sich pro Eingabegerät unabhängig invertieren.
struct CameraInputOptions {
    bool mouseInvertX{false};
    bool mouseInvertY{true};
    bool controllerInvertX{true};
    bool controllerInvertY{true};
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
    bool isMouseButtonReleased(int button); // fallende Flanke
    bool isMouseButtonHeld(int button);    // solange gedrückt

    // Gamepad
    [[nodiscard]] bool hasGamepad() const;
    bool isGamepadButtonPressed(int button);
    bool isGamepadButtonReleased(int button);
    bool isGamepadButtonHeld(int button);
    float getGamepadAxis(int axis) const;

    // Geräteunabhängige Aktionsabfrage. Mehrere Bindings derselben Aktion
    // werden als ODER ausgewertet.
    bool isPressed(InputAction action) const;
    bool isHeld(InputAction action) const;
    bool isReleased(InputAction action) const;

    // Bindings zur Laufzeit ändern und als JSON-Konfiguration speichern/laden.
    bool setBindings(InputAction action, const std::vector<InputBinding>& bindings);
    bool addBinding(InputAction action, InputBinding binding);
    void clearBindings(InputAction action);
    std::vector<InputBinding> getBindings(InputAction action) const;
    void resetDefaultBindings();
    bool loadBindings(const std::string& path);
    bool saveBindings(const std::string& path) const;
    inline static constexpr char DEFAULT_BINDINGS_PATH[] = "assets/config/input_bindings.json";
    void setCameraInputOptions(const CameraInputOptions& options);
    CameraInputOptions getCameraInputOptions() const;

    // Kombiniert (Keyboard + Gamepad)
    bool inputTriggered(int keyboardKey, int gamepadButton);
    bool inputJumpTriggered();
    bool inputSprintTriggered();
    bool inputAbility01Triggered();

    // Richtung
    // Bewegung: X = seitlich, Y = hoch/runter, Z = vor/zurück.
    // Tastaturwerte (-1/0/+1) und linker Stick werden im selben Vektor kombiniert.
    glm::vec3 getMovementInput();
    glm::vec2 getDirectionalInput(); // Kompatibilitätszugriff: X = seitlich, Y = vor/zurück

    // Anzahl aktuell gedrückter Tasten / Buttons
    int getPressedKeyCount() const;
    int getPressedButtonCount() const;

    glm::vec3 getLeftStickDirection() const;  // X/Z = Bewegung
    glm::vec3 getRightStickDirection() const; // Kamera X/Y, Invertierung siehe CameraInputOptions
    glm::vec3 getMouseDelta() const;          // Kamera-X/Y mit konfigurierbarer Invertierung
    // Blickwinkeländerung in Grad; Maus und rechter Stick, jeweils invertierbar.
    glm::vec3 getCameraInput(float deltaTime, float mouseSensitivity,
                             float stickDegreesPerSecond = 10.0f) const;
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
    static constexpr std::size_t ACTION_COUNT = static_cast<std::size_t>(InputAction::Count);

    struct ActionState {
        bool down{false};
        bool pressed{false};
        bool released{false};
    };

    std::array<std::vector<InputBinding>, ACTION_COUNT> actionBindings{};
    std::array<ActionState, ACTION_COUNT> actionStates{};
    CameraInputOptions cameraInputOptions{};

    mutable std::mutex inputMutex;

    std::vector<bool> keyDownRaw      = std::vector<bool>(KEY_COUNT, false);
    std::vector<bool> keyDown         = std::vector<bool>(KEY_COUNT, false);
    std::vector<bool> keyDownLastFrame = std::vector<bool>(KEY_COUNT, false);
    std::vector<bool> keyTrigger      = std::vector<bool>(KEY_COUNT, false);

    std::vector<bool> mouseDownRaw       = std::vector<bool>(MOUSE_BUTTON_COUNT, false);
    std::vector<bool> mouseDown          = std::vector<bool>(MOUSE_BUTTON_COUNT, false);
    std::vector<bool> mouseDownLastFrame = std::vector<bool>(MOUSE_BUTTON_COUNT, false);
    std::vector<bool> mouseTrigger       = std::vector<bool>(MOUSE_BUTTON_COUNT, false);

    bool gamepadConnected{false};
    bool lastConnectedGamepad{false};
    int  disconnectedFrames{0};
    std::array<unsigned char, GAMEPAD_BUTTON_COUNT> gamepadButtonsRaw{};
    std::array<unsigned char, GAMEPAD_BUTTON_COUNT> gamepadButtons{};
    std::array<unsigned char, GAMEPAD_BUTTON_COUNT> gamepadButtonsLastFrame{};
    std::array<unsigned char, GAMEPAD_BUTTON_COUNT> gamepadButtonsTriggered{};
    std::array<float, GAMEPAD_AXIS_COUNT> gamepadAxes{};

    void pollGamepad(GLFWwindow *nativeWindow);
    void checkConnected();
    void updateActionStates();
    bool isBindingDown(const InputBinding& binding) const;

    bool f11PrevRaw = false;

    glm::vec2 mousePos{0.0f, 0.0f};
    glm::vec2 mouseDeltaRaw{0.0f, 0.0f};
    glm::vec2 mouseDelta{0.0f, 0.0f};
    bool mouseFirstFrame{true};

};

#endif //GAME_ENVIROMENT_INPUTMANAGER_H
