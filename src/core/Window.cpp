//
// Created by Konstantin on 01.09.2025.
//

#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include "core/Window.h"
#include <iostream>

#include "glm/ext/matrix_clip_space.hpp"


Window::Window(int width, int height, const std::string &title)
    : width(width), height(height), title(title), window(nullptr) {
}

Window::~Window() {
    terminate();
}

bool Window::init() {
    if (!glfwInit()) {
        std::cerr << "GLFW Init failed!" << std::endl;
        return false;
    }

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

    window = glfwCreateWindow(width, height, title.c_str(), nullptr, nullptr);
    if (!window) {
        std::cerr << "Window creation failed!" << std::endl;
        glfwTerminate();
        return false;
    }

    glfwMakeContextCurrent(window);
    glfwSwapInterval(0);

    if (!gladLoadGLLoader((GLADloadproc) glfwGetProcAddress)) {
        std::cerr << "Failed to initialize GLAD!" << std::endl;
        return false;
    }
    glfwSetWindowUserPointer(window, this);          // wichtig!
    glfwSetFramebufferSizeCallback(window, framebufferSizeCallback);

    return true;
}

void Window::draw(unsigned int vao, int indices) {
    glBindVertexArray(vao);
    glDrawElements(GL_TRIANGLES, indices, GL_UNSIGNED_INT, 0);
}


bool Window::shouldClose() const {
    return glfwWindowShouldClose(window);
}

void Window::processInput() {
    if (glfwGetKey(window, GLFW_KEY_ESCAPE) == GLFW_PRESS) {
        glfwSetWindowShouldClose(window, true);
    }
    glfwPollEvents();
}

void Window::swapBuffers() {
    glfwSwapBuffers(window);
}

void Window::terminate() {
    if (window) {
        glfwSetFramebufferSizeCallback(window, nullptr);
        glfwSetWindowUserPointer(window, nullptr);
        glfwDestroyWindow(window);
        window = nullptr;
    }
    glfwTerminate();
}


glm::mat4 Window::getProjektion() const {
    if (width <= 0 || height <= 0) {
        return glm::mat4(1.0f);
    }

    return glm::perspective(glm::radians(45.0f), (float)width/(float)height, 0.1f, 110.0f);
}

// Statische Variante: nimmt direkt das GLFWwindow

// Callback: aktualisiert Viewport und merkt sich neue Größe
void Window::framebufferSizeCallback(GLFWwindow* win, int w, int h) {
    if (!win) return;

    auto *self = static_cast<Window *>(glfwGetWindowUserPointer(win));
    if (!self) return;

    // Schutz: Callback kann noch feuern, wenn kein gültiger Kontext mehr existiert
    if (glfwGetCurrentContext() != win) return;

    glViewport(0, 0, w, h);

    self->width  = w;
    self->height = h;
}
