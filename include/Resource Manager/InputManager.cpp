//
// Created by Konstantin on 22.11.2025.
//

#include "InputManager.h"

InputManager::InputManager(Window *window) {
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