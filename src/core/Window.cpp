//
// Created by Konstantin on 01.09.2025.
//

#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include "core/Window.h"
#include <atomic>
#include <iostream>

#include "glm/ext/matrix_clip_space.hpp"

namespace {
std::atomic<unsigned int> g_windowCount{0};
std::atomic<bool> g_glfwInitialised{false};

void terminateGlfwIfUnused() {
    if (g_windowCount.load() == 0 && g_glfwInitialised.load()) {
        glfwTerminate();
        g_glfwInitialised.store(false);
    }
}
}


Window::Window(int width, int height, const std::string &title)
    : width(width), height(height), title(title), window(nullptr) {
}

Window::~Window() {
    terminate();
}

bool Window::init() {
    if (!g_glfwInitialised.load()) {
        if (!glfwInit()) {
            std::cerr << "GLFW Init failed!" << std::endl;
            return false;
        }
        g_glfwInitialised.store(true);
    }

    if (window) {
        return true;
    }

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

    window = glfwCreateWindow(width, height, title.c_str(), nullptr, nullptr);
    if (!window) {
        std::cerr << "Window creation failed!" << std::endl;
        terminate();
        return false;
    }

    g_windowCount.fetch_add(1);

    glfwMakeContextCurrent(window);
    glfwSwapInterval(0);

    if (!gladLoadGLLoader((GLADloadproc) glfwGetProcAddress)) {
        std::cerr << "Failed to initialize GLAD!" << std::endl;
        glfwDestroyWindow(window);
        window = nullptr;
        g_windowCount.fetch_sub(1);
        terminateGlfwIfUnused();
        return false;
    }
    glfwSetWindowUserPointer(window, this);          // wichtig!
    glfwSetFramebufferSizeCallback(window, framebufferSizeCallback);

    return true;
}

void Window::draw(unsigned int vao, int indices, GLenum indexType) {
    glBindVertexArray(vao);
    glDrawElements(GL_TRIANGLES, indices, indexType, nullptr);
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
        glfwDestroyWindow(window);
        window = nullptr;
        if (g_windowCount.load() > 0) {
            g_windowCount.fetch_sub(1);
        }
    }
    terminateGlfwIfUnused();
}


glm::mat4 Window::getProjektion() const {
    return getProjectionFor(window);
}

// Statische Variante: nimmt direkt das GLFWwindow

glm::mat4 Window::getProjectionFor(GLFWwindow* win) {
    if (win == nullptr) {
        return glm::mat4(1.0f);
    }

    int w = 0;
    int h = 0;
    glfwGetFramebufferSize(win, &w, &h);
    if (w <= 0 || h <= 0) {
        return glm::mat4(1.0f);
    }

    return glm::perspective(glm::radians(45.0f), static_cast<float>(w) / static_cast<float>(h), 0.1f, 110.0f);
}

// Callback: aktualisiert Viewport und merkt sich neue Größe
void Window::framebufferSizeCallback(GLFWwindow* win, int w, int h) {
    // Viewport anpassen
    glViewport(0, 0, w, h);

    // gespeicherte Größe aktualisieren
    auto* self = static_cast<Window*>(glfwGetWindowUserPointer(win));
    if (self) {
        self->width  = w;
        self->height = h;
    }
}
