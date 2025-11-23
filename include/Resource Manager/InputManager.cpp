//
// Created by Konstantin on 22.11.2025.
//

#include "InputManager.h"

InputManager::InputManager(Window *window) : window(window) {
}
void InputManager::processInput() {
    GLFWwindow* native = window->getGLFWwindow();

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
    // Wir starten mit der zuletzt aufgelösten Richtung
    glm::vec2 movementDirection = lastResolvedDirection;

    const bool isForwardHeld   = isKeyHeld(static_cast<int>(key::FORWARD));
    const bool isBackwardHeld  = isKeyHeld(static_cast<int>(key::BACKWARD));
    const bool isRightHeld     = isKeyHeld(static_cast<int>(key::RIGHT));
    const bool isLeftHeld      = isKeyHeld(static_cast<int>(key::LEFT));

    const bool isForwardPressedThisFrame  = isKeyPressed(static_cast<int>(key::FORWARD));
    const bool isBackwardPressedThisFrame = isKeyPressed(static_cast<int>(key::BACKWARD));
    const bool isRightPressedThisFrame    = isKeyPressed(static_cast<int>(key::RIGHT));
    const bool isLeftPressedThisFrame     = isKeyPressed(static_cast<int>(key::LEFT));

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
            movementDirection.y = 1.0f;   // W wurde zuletzt gedrückt
        } else if (isBackwardPressedThisFrame) {
            movementDirection.y = -1.0f;  // S wurde zuletzt gedrückt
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
            movementDirection.x = 1.0f;   // D zuletzt gedrückt
        } else if (isLeftPressedThisFrame) {
            movementDirection.x = -1.0f;  // A zuletzt gedrückt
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
