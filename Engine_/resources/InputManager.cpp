//
// Created by Konstantin on 22.11.2025.
//

#include "InputManager.h"

#include <iostream>

InputManager::InputManager(Window &window) : window(window) {
}

void InputManager::pollFromMainThread() {
    GLFWwindow *native = window.getGLFWwindow();
    window.processInput();
    std::lock_guard<std::mutex> lock(inputMutex);
    for (int key = 0; key < KEY_COUNT; ++key) {
        keyDownRaw[key] = (glfwGetKey(native, key) == GLFW_PRESS);
    }
    for (int b = 0; b < MOUSE_BUTTON_COUNT; ++b) {
        mouseDownRaw[b] = (glfwGetMouseButton(native, b) == GLFW_PRESS);
    }
    pollGamepad(native); // GLFW-Gamepad-Calls nur hier

    double mx, my;
    glfwGetCursorPos(native, &mx, &my);
    if (mouseFirstFrame) {
        mousePos = glm::vec2(mx, my);
        mouseFirstFrame = false;
    }
    mouseDeltaRaw += glm::vec2(mx - mousePos.x, my - mousePos.y);
    mousePos = glm::vec2(mx, my);

    // F11 hier auf Main-Thread auswerten (glfwSetWindowMonitor muss Main-Thread sein)
    bool f11Now = keyDownRaw[GLFW_KEY_F11];
    if (f11Now && !f11PrevRaw) {
        window.setFullscreen(!window.isFullscreen());
    }
    f11PrevRaw = f11Now;
}

void InputManager::processInput() {
    std::lock_guard<std::mutex> lock(inputMutex);

    // Trigger-Berechnung aus gecachtem Raw-State (kein GLFW)
    keyDownLastFrame = keyDown;
    keyDown = keyDownRaw;
    for (int key = 0; key < KEY_COUNT; ++key) {
        keyTrigger[key] = (keyDown[key] && !keyDownLastFrame[key]);
    }

    mouseDownLastFrame = mouseDown;
    mouseDown = mouseDownRaw;
    for (int b = 0; b < MOUSE_BUTTON_COUNT; ++b) {
        mouseTrigger[b] = (mouseDown[b] && !mouseDownLastFrame[b]);
    }

    for (int i = 0; i < GAMEPAD_BUTTON_COUNT; ++i) {
        gamepadButtonsLastFrame[i] = gamepadButtons[i];
        gamepadButtons[i] = gamepadButtonsRaw[i];
        const bool pressedNow  = gamepadButtons[i] == GLFW_PRESS;
        const bool pressedLast = gamepadButtonsLastFrame[i] == GLFW_PRESS;
        gamepadButtonsTriggered[i] = (pressedNow && !pressedLast) ? GLFW_PRESS : GLFW_RELEASE;
    }

    triggerLeftForUpdate  = triggerLeftTriggered;
    triggerRightForUpdate = triggerRightTriggered;
    triggerLeftTriggered  = false;
    triggerRightTriggered = false;
    mouseDelta = mouseDeltaRaw;
    mouseDeltaRaw = glm::vec2(0.0f);
    checkConnected();
}

void InputManager::checkConnected() {
    if (lastConnectedGamepad != gamepadConnected) {
        lastConnectedGamepad = gamepadConnected;
    }
}

int InputManager::getPressedKeyCount() const {
    int count = 0;
    for (int i = 0; i < KEY_COUNT; ++i)
        if (keyDown[i]) ++count;
    return count;
}

int InputManager::getPressedButtonCount() const {
    if (!gamepadConnected) return 0;
    int count = 0;
    for (int i = 0; i < GAMEPAD_BUTTON_COUNT; ++i)
        if (gamepadButtons[i] == GLFW_PRESS) ++count;
    return count;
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

bool InputManager::isMouseButtonPressed(int button) {
    if (button < 0 || button >= MOUSE_BUTTON_COUNT) return false;
    return mouseTrigger[button];
}

bool InputManager::isMouseButtonHeld(int button) {
    if (button < 0 || button >= MOUSE_BUTTON_COUNT) return false;
    return mouseDown[button];
}

glm::vec2 InputManager::getDirectionalInput() {
    if (gamepadConnected) {
        glm::vec2 leftStickDirection = getLeftStickDirection();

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
    if (gamepadConnected) {
        return isGamepadButtonHeld(static_cast<int>(GamePad::JUMP))
               || isKeyPressed(static_cast<int>(KeyBord::JUMP));
    }
    return isKeyPressed(static_cast<int>(KeyBord::JUMP));
}

bool InputManager::inputJumpHeld() {
    if (gamepadConnected) {
        return isGamepadButtonHeld(static_cast<int>(GamePad::JUMP))
               || isKeyHeld(static_cast<int>(KeyBord::JUMP));
    }
    return isKeyHeld(static_cast<int>(KeyBord::JUMP));
}

bool InputManager::inputSprintTriggered() {
    if (gamepadConnected) {
        return isGamepadButtonHeld(static_cast<int>(GamePad::SPRINT))
               || isKeyHeld(static_cast<int>(KeyBord::SPRINT));
    }
    return isKeyHeld(static_cast<int>(KeyBord::SPRINT));
}

bool InputManager::inputAbility01Triggered() {
    if (gamepadConnected) {
        return triggerLeftForUpdate || isKeyPressed(static_cast<int>(KeyBord::ABILITY01));
    }
    return isKeyPressed(static_cast<int>(KeyBord::ABILITY01));
}

bool InputManager::inputAbility02Triggered() {
    if (gamepadConnected) {
        return triggerRightForUpdate;
    }
    return false;
}

bool InputManager::inputDashTriggered() {
    if (gamepadConnected) {
        return isGamepadButtonPressed(static_cast<int>(GamePad::DASH));
    }
    return false;
}

void InputManager::pollGamepad(GLFWwindow *nativeWindow) {
    if (!nativeWindow) {
        gamepadConnected = false;
        gamepadButtons.fill(GLFW_RELEASE);
        gamepadButtonsTriggered.fill(GLFW_RELEASE);
        gamepadAxes.fill(0.0f);
        return;
    }

    bool wasConnected = gamepadConnected;

    bool isPresent = glfwJoystickPresent(GLFW_JOYSTICK_1) != 0 &&
                     glfwJoystickIsGamepad(GLFW_JOYSTICK_1) != 0;

    if (!isPresent) {
        disconnectedFrames++;
        if (disconnectedFrames > 5) {
            gamepadConnected = false;
            gamepadButtons.fill(GLFW_RELEASE);
            gamepadButtonsTriggered.fill(GLFW_RELEASE);
            gamepadAxes.fill(0.0f);
        }
        return;
    }
    disconnectedFrames = 0;
    gamepadConnected = true;

    if (!wasConnected) {
        const char* padName = glfwGetGamepadName(GLFW_JOYSTICK_1);
        std::cout << "[input] Gamepad verbunden: " << (padName ? padName : "unbekannt")
                  << " — rechter Stick steuert die Blickrichtung mit\n";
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
        gamepadButtonsRaw[buttonIndex] = state.buttons[buttonIndex];
        if (!wasConnected) {
            gamepadButtonsRaw[buttonIndex] = GLFW_RELEASE;
        }
    }

    float prevLeft  = gamepadAxes[GLFW_GAMEPAD_AXIS_LEFT_TRIGGER];
    float prevRight = gamepadAxes[GLFW_GAMEPAD_AXIS_RIGHT_TRIGGER];

    for (int axisIndex = 0; axisIndex < GAMEPAD_AXIS_COUNT; ++axisIndex) {
        gamepadAxes[axisIndex] = state.axes[axisIndex];
    }

    if (gamepadAxes[GLFW_GAMEPAD_AXIS_LEFT_TRIGGER]  > TRIGGER_THRESHOLD && prevLeft  <= TRIGGER_THRESHOLD)
        triggerLeftTriggered  = true;
    if (gamepadAxes[GLFW_GAMEPAD_AXIS_RIGHT_TRIGGER] > TRIGGER_THRESHOLD && prevRight <= TRIGGER_THRESHOLD)
        triggerRightTriggered = true;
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

    // Deadzone anwenden + auf [0..1] remappen
    float length = glm::length(stickDirection);
    if (length < deadzone) {
        return glm::vec2(0.0f);
    }

    // [deadzone..1] → [0..1] damit bei vollem Ausschlag auch volle Geschwindigkeit
    float remapped = (length - deadzone) / (1.0f - deadzone);
    remapped = glm::clamp(remapped, 0.0f, 1.0f);
    stickDirection = (stickDirection / length) * remapped;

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

    float remapped = (length - deadzone) / (1.0f - deadzone);
    remapped = glm::clamp(remapped, 0.0f, 1.0f);
    stickDirection = (stickDirection / length) * remapped;

    return stickDirection;
}

bool InputManager::inputJumpRelease() {
    if (gamepadConnected) {
        return isGamepadButtonReleased(static_cast<int>(GamePad::JUMP))
               || isKeyReleased(static_cast<int>(KeyBord::JUMP));
    }
    return isKeyReleased(static_cast<int>(KeyBord::JUMP));
}

glm::vec2 InputManager::getMouseDelta() const {
    return mouseDelta;
}

void InputManager::resetMouseDelta() {
    std::lock_guard<std::mutex> lock(inputMutex);
    mouseFirstFrame = true;
    mouseDeltaRaw   = glm::vec2(0.0f);
    mouseDelta      = glm::vec2(0.0f);
}
