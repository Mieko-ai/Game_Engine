//
// Created by Konstantin on 22.11.2025.
//

#include "Resources/InputManager.h"

#include <iostream>

InputManager::InputManager(Window &window) : window(window) {
}

void InputManager::processInput() {
    GLFWwindow *native = window.getGLFWwindow();
    window.processInput();

    // 1. Zustand vom letzten Frame sichern
    keyDownLastFrame = keyDown;

    // 2. Aktuellen Zustand abfragen
    for (int key = 0; key < KEY_COUNT; ++key) {
        keyDown[key] = (glfwGetKey(native, key) == GLFW_PRESS);
    }

    // 3. Rising edge detection (Taste wurde in diesem Frame gedrückt)
    for (int key = 0; key < KEY_COUNT; ++key) {
        keyTrigger[key] = (keyDown[key] && !keyDownLastFrame[key]);
    }

    if (isGamepadButtonPressed(GLFW_GAMEPAD_BUTTON_A)) {
        std::cout << "hello" << std::endl;
    }

    pollGamepad(native);
    checkConnected();
    if (isKeyPressed(GLFW_KEY_F11)) {
        window.setFullscreen(!window.isFullscreen());
    }
}

bool InputManager::isKeyPressed(int keycode) {
    // key triggert
    return keyTrigger[keycode];
}

bool InputManager::isKeyReleased(int keycode) {
    // return state of !keyDown aber last frame true
    return !keyDown[keycode] && keyDownLastFrame[keycode];
}

bool InputManager::isKeyHeld(int keycode) {
    // return state of key down + lastframe
    return keyDown[keycode];
}

glm::vec2 InputManager::getDirectionalInput() {
    if (gamepadConnected) {
        glm::vec2 leftStickDirection = getLeftStickDirection();

        // Wenn der Stick eine relevante Richtung hat, nimm die direkt:
        if (glm::length(leftStickDirection) > 0.0f) {
            lastResolvedDirection = leftStickDirection;
            return leftStickDirection;
        }
        // Wenn Stick neutral ist, fällst du automatisch auf Keyboard zurück.
    }
    // Wir starten mit der zuletzt aufgelösten Richtung
    glm::vec2 movementDirection = lastResolvedDirection;

    const bool isForwardHeld = isKeyHeld(static_cast<int>(KeyBord::FORWARD));
    const bool isBackwardHeld = isKeyHeld(static_cast<int>(KeyBord::BACKWARD));
    const bool isRightHeld = isKeyHeld(static_cast<int>(KeyBord::RIGHT));
    const bool isLeftHeld = isKeyHeld(static_cast<int>(KeyBord::LEFT));

    const bool isForwardPressedThisFrame = isKeyPressed(static_cast<int>(KeyBord::FORWARD));
    const bool isBackwardPressedThisFrame = isKeyPressed(static_cast<int>(KeyBord::BACKWARD));
    const bool isRightPressedThisFrame = isKeyPressed(static_cast<int>(KeyBord::RIGHT));
    const bool isLeftPressedThisFrame = isKeyPressed(static_cast<int>(KeyBord::LEFT));

    // ---------- Vertikale Achse (W / S) ----------
    if (isForwardHeld && !isBackwardHeld) {
        // Nur vorwärts gedrückt
        movementDirection.y = 1.0f;
    } else if (!isForwardHeld && isBackwardHeld) {
        // Nur rückwärts gedrückt
        movementDirection.y = -1.0f;
    } else if (isForwardHeld && isBackwardHeld) {
        // Beide gehalten → letzte Taste gewinnt
        if (isForwardPressedThisFrame) {
            movementDirection.y = 1.0f; // W wurde zuletzt gedrückt
        } else if (isBackwardPressedThisFrame) {
            movementDirection.y = -1.0f; // S wurde zuletzt gedrückt
        } else {
            // Keine neue von beiden in diesem Frame gedrückt
            // → bisherige Richtung beibehalten ODER neutralisieren
            // Hier: beibehalten, damit "letzte Taste" erhalten bleibt
        }
    } else {
        // Keine der beiden gedrückt
        movementDirection.y = 0.0f;
    }

    // ---------- Horizontale Achse (A / D) ----------
    if (isRightHeld && !isLeftHeld) {
        movementDirection.x = 1.0f;
    } else if (!isRightHeld && isLeftHeld) {
        movementDirection.x = -1.0f;
    } else if (isRightHeld && isLeftHeld) {
        if (isRightPressedThisFrame) {
            movementDirection.x = 1.0f; // D zuletzt gedrückt
        } else if (isLeftPressedThisFrame) {
            movementDirection.x = -1.0f; // A zuletzt gedrückt
        } else {
            // Beide gehalten, aber keine neue Kante → alte Richtung behalten
        }
    } else {
        movementDirection.x = 0.0f;
    }

    // Diagonale normalisieren, damit Geschwindigkeit gleich bleibt
    float currentLength = glm::length(movementDirection);
    if (currentLength > 1.0f) {
        movementDirection = glm::normalize(movementDirection);
    }

    // Für das nächste Frame speichern (für das "last wins"-Verhalten)
    lastResolvedDirection = movementDirection;

    return movementDirection;
}

bool InputManager::isGamepadButtonPressed(int button) {
    if (!gamepadConnected || button < 0 || button >= GAMEPAD_BUTTON_COUNT) {
        return false;
    }
    return gamepadButtonsTriggered[button] == GLFW_PRESS;
}

bool InputManager::isGamepadButtonReleased(int button) {
    if (!gamepadConnected || button < 0 || button >= GAMEPAD_BUTTON_COUNT) {
        return false;
    }
    return gamepadButtons[button] == GLFW_RELEASE && gamepadButtonsLastFrame[button] == GLFW_PRESS;
}

bool InputManager::isGamepadButtonHeld(int button) {
    if (!gamepadConnected || button < 0 || button >= GAMEPAD_BUTTON_COUNT) {
        return false;
    }
    return gamepadButtons[button] == GLFW_PRESS;
}

float InputManager::getGamepadAxis(int axis) const {
    if (!gamepadConnected || axis < 0 || axis >= GAMEPAD_AXIS_COUNT) {
        return 0.0f;
    }
    return gamepadAxes[axis];
}

bool InputManager::inputTriggered(int keyboardKey, int gamepadButton) {
    if (gamepadConnected) {
        return isGamepadButtonPressed(gamepadButton)
               || isKeyPressed(keyboardKey);
    }
    return isKeyPressed(keyboardKey);
}
bool InputManager::inputJumpTriggered() {
    return inputTriggered(static_cast<int>(KeyBord::JUMP),static_cast<int>(GamePad::JUMP) );
}

bool InputManager::inputSprintTriggered() {
    return inputTriggered(static_cast<int>(KeyBord::SPRINT), static_cast<int>(GamePad::SPRINT));
}

bool InputManager::inputAbility01Triggered() {
    return inputTriggered(static_cast<int>(KeyBord::ABILITY01), static_cast<int>(GamePad::ABILITY01));
}
void InputManager::pollGamepad(GLFWwindow *nativeWindow) {
    if (!nativeWindow) {
        gamepadConnected = false;
        gamepadButtons.fill(GLFW_RELEASE);
        gamepadButtonsTriggered.fill(GLFW_RELEASE);
        gamepadAxes.fill(0.0f);
        return;
    }

    gamepadButtonsLastFrame = gamepadButtons;
    gamepadConnected = glfwJoystickPresent(GLFW_JOYSTICK_1) &&
                       glfwJoystickIsGamepad(GLFW_JOYSTICK_1);

    if (!gamepadConnected) {
        gamepadButtons.fill(GLFW_RELEASE);
        gamepadButtonsTriggered.fill(GLFW_RELEASE);
        gamepadAxes.fill(0.0f);
        return;
    }

    GLFWgamepadstate state{};
    if (!glfwGetGamepadState(GLFW_JOYSTICK_1, &state)) {
        gamepadConnected = false;
        gamepadButtons.fill(GLFW_RELEASE);
        gamepadButtonsTriggered.fill(GLFW_RELEASE);
        gamepadAxes.fill(0.0f);
        return;
    }

    for (int buttonIndex = 0; buttonIndex < GAMEPAD_BUTTON_COUNT; ++buttonIndex) {
        gamepadButtons[buttonIndex] = state.buttons[buttonIndex];
        const bool pressedNow = state.buttons[buttonIndex] == GLFW_PRESS;
        const bool pressedLast = gamepadButtonsLastFrame[buttonIndex] == GLFW_PRESS;
        gamepadButtonsTriggered[buttonIndex] = (pressedNow && !pressedLast) ? GLFW_PRESS : GLFW_RELEASE;

        if (gamepadButtonsTriggered[buttonIndex] == GLFW_PRESS) {
            std::cout << "Gamepad button " << buttonIndex << " pressed" << std::endl;
        }
    }

    for (int axisIndex = 0; axisIndex < GAMEPAD_AXIS_COUNT; ++axisIndex) {
        gamepadAxes[axisIndex] = state.axes[axisIndex];
    }
}

glm::vec2 InputManager::getLeftStickDirection() const {
    if (!gamepadConnected) {
        return glm::vec2(0.0f);
    }

    // Rohwerte aus GLFW-Gamepad-Achsen
    float rawX = getGamepadAxis(GLFW_GAMEPAD_AXIS_LEFT_X);
    float rawY = getGamepadAxis(GLFW_GAMEPAD_AXIS_LEFT_Y);

    // Deadzone, damit kleine Wackler ignoriert werden
    const float deadzone = 0.2f;

    glm::vec2 stickDirection(rawX, rawY);

    // Nintendo / viele Controller haben Y nach unten positiv → invertieren, wenn du "nach oben = +1" willst:
    stickDirection.y = -stickDirection.y;

    // Deadzone anwenden
    float length = glm::length(stickDirection);
    if (length < deadzone) {
        return glm::vec2(0.0f);
    }

    // Optional: auf 1 normalisieren, damit diagonale Geschwindigkeit nicht größer wird
    if (length > 1.0f) {
        stickDirection /= length;
    }

    return stickDirection;
}

glm::vec2 InputManager::getRightStickDirection() const {
    if (!gamepadConnected) {
        return glm::vec2(0.0f);
    }

    float rawX = getGamepadAxis(GLFW_GAMEPAD_AXIS_RIGHT_X);
    float rawY = getGamepadAxis(GLFW_GAMEPAD_AXIS_RIGHT_Y);

    const float deadzone = 0.2f;

    glm::vec2 stickDirection(rawX, rawY);

    // Auch hier Y invertieren, wenn du "hoch = +1" willst
    stickDirection.y = -stickDirection.y;

    float length = glm::length(stickDirection);
    if (length < deadzone) {
        return glm::vec2(0.0f);
    }

    if (length > 1.0f) {
        stickDirection /= length;
    }

    return stickDirection;
}
