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

    // Richtung initialisieren (0 = keine Bewegung)
    glm::vec2 movementDirection(0.0f, 0.0f);

    // Eingaben sammeln
    if (isKeyHeld(static_cast<int>(key::FORWARD))) {
        movementDirection.y += 1.0f;
    }

    if (isKeyHeld(static_cast<int>(key::BACKWARD))) {
        movementDirection.y -= 1.0f;
    }

    if (isKeyHeld(static_cast<int>(key::RIGHT))) {
        movementDirection.x += 1.0f;
    }

    if (isKeyHeld(static_cast<int>(key::LEFT))) {
        movementDirection.x -= 1.0f;
    }

    // Diagonalbewegung verhindern (normalize, aber NUR wenn Länge > 1)
    // Normalisiert auf (ungefähr) 1 → gleiche Geschwindigkeit wie geradeaus
    float length = glm::length(movementDirection);
    if (length > 1.0f) {
        movementDirection = glm::normalize(movementDirection);
    }

    return movementDirection;
}
