//
// Created by Konstantin on 01.09.2025.
//

#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include "Render/Window.h"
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

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 6);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

    window = glfwCreateWindow(width, height, title.c_str(), nullptr, nullptr);
    if (!window) {
        std::cerr << "Window creation failed!" << std::endl;
        glfwTerminate();
        return false;
    }
    GLFWmonitor* monitor = glfwGetPrimaryMonitor();
    if (monitor) {
        int mx, my, mw, mh;
        glfwGetMonitorWorkarea(monitor, &mx, &my, &mw, &mh);
        int xpos = mx + (mw - width) / 2;
        int ypos = my + (mh - height) / 2;
        glfwSetWindowPos(window, xpos, ypos);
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
    glfwDestroyWindow(window);
    glfwTerminate();
}


glm::mat4 Window::getProjektion() const {
    if (width <= 0 || height <= 0) {
        return glm::mat4(1.0f);
    }

    // Near-Plane 0.5 (nicht 0.1!): die 24-Bit-Depth-Präzision skaliert mit
    // ~z²/(near·2²⁴) — bei near=0.1 sind es auf 3 km schon ~5 m Tiefenrauschen,
    // Fern-Terrain mit Block-Stufen flackert dann beim Bewegen (Z-Shimmering).
    // near=0.5 verfünffacht die Präzision überall; nächster Ausbau wäre Reverse-Z.
    return glm::perspective(glm::radians(45.0f), (float)width/(float)height, 0.5f, farPlane_);
}

// Statische Variante: nimmt direkt das GLFWwindow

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



void Window::setFullscreen(bool enable) {
    if (!window) return;
    if (enable == fullscreen) return;

    if (enable) {
        // aktuelle Fensterposition und -größe sichern
        glfwGetWindowPos(window, &prevX, &prevY);
        glfwGetWindowSize(window, &prevW, &prevH);

        GLFWmonitor* monitor = glfwGetPrimaryMonitor();
        if (!monitor) return;

        const GLFWvidmode* mode = glfwGetVideoMode(monitor);
        if (!mode) return;

        // echtes Vollbild: an Monitor "andocken"
        glfwSetWindowMonitor(window, monitor, 0, 0, mode->width, mode->height, mode->refreshRate);
        fullscreen = true;
    } else {
        // zurück in Fenstermodus: vorherige Position und Größe wiederherstellen
        glfwSetWindowMonitor(window, nullptr, prevX, prevY, prevW, prevH, 0);
        fullscreen = false;
    }
}

bool Window::isFullscreen() const { return fullscreen; }

void Window::clear() {
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
 //   glClearColor(1.f, 1.f, 1.f, 1.0f);
    glClearColor(0.f, 0.f, 0.f, 0.0f);

}



