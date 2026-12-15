//
// Created by Konstantin on 01.09.2025.
//

#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include "Window.h"
#include <iostream>
#include <cmath>

#include "glm/ext/matrix_clip_space.hpp"
#include "render/ReverseZ.h"

// MSAA-Sample-Zahl für Default-FB UND Szene-FBO (müssen übereinstimmen, sonst
// verweigert der endScene-Blit). Gegen geometrisches Aliasing (Moiré) auf
// fernen, sub-pixel-kleinen Block-Flächen. Laufzeit-Toggle: Taste M (glEnable/
// glDisable(GL_MULTISAMPLE)) — Default an.
static constexpr int kMsaaSamples = 8;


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
    glfwWindowHint(GLFW_SAMPLES, kMsaaSamples); // multisampled Default-FB (MSAA)
    glfwWindowHint(GLFW_SRGB_CAPABLE, GLFW_TRUE);

    window = glfwCreateWindow(width, height, title.c_str(), nullptr, nullptr);
    if (!window) {
        std::cerr << "Window creation failed!" << std::endl;
        glfwTerminate();
        return false;
    }
    srgbDefaultFramebuffer_ = glfwGetWindowAttrib(window, GLFW_SRGB_CAPABLE) == GLFW_TRUE;
    if (!srgbDefaultFramebuffer_)
        std::cerr << "[Window] Default framebuffer ist nicht sRGB-faehig; Farbtexturen koennen dunkler erscheinen.\n";
    GLFWmonitor* monitor = glfwGetPrimaryMonitor();
    if (monitor) {
        int mx, my, mw, mh;
        glfwGetMonitorWorkarea(monitor, &mx, &my, &mw, &mh);
        int xpos = mx + (mw - width) / 2;
        int ypos = my + (mh - height) / 2;
        glfwSetWindowPos(window, xpos, ypos);
    }

    glfwMakeContextCurrent(window);
    setVSync(false); // Startwert; game.json setzt es in TerrainWorld::setUpWorld

    if (!gladLoadGLLoader((GLADloadproc) glfwGetProcAddress)) {
        std::cerr << "Failed to initialize GLAD!" << std::endl;
        return false;
    }
    glEnable(GL_MULTISAMPLE); // MSAA aktiv (Default-FB ist multisampled); Taste M togglet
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


// Gemeinsame Projektionsparameter. Near 0.5 bleibt (unter Reverse-Z egal für die
// Präzision, schützt aber weiter vor Near-Clipping-Überraschungen).
static constexpr float kFovY  = 0.785398163f; // radians(45)
static constexpr float kNearP = 0.5f;

glm::mat4 Window::getProjektion() const {
    if (width <= 0 || height <= 0) {
        return glm::mat4(1.0f);
    }
    const float aspect = (float)width / (float)height;

    if (render::reverseZ()) {
        // Finite Reverse-Z ([0,1]-Clip, near→1, far→0). Finite far (kein Infinite)
        // hält die Gribb-Hartmann-Frustum-Extraktion über getFrustumProjektion()
        // gültig. Verlangt glClipControl(ZERO_TO_ONE), glDepthFunc(GL_GREATER),
        // Clear-Depth 0 (alles in Window::beginScene) + eine 32F-Tiefe (FBO).
        const float f  = 1.0f / std::tan(kFovY * 0.5f);
        const float n  = kNearP;
        const float fp = farPlane_;
        glm::mat4 M(0.0f); // glm ist spaltenweise: M[col][row]
        M[0][0] = f / aspect;
        M[1][1] = f;
        M[2][2] = n / (fp - n);        // row2,col2
        M[2][3] = -1.0f;               // row3,col2
        M[3][2] = fp * n / (fp - n);   // row2,col3
        return M;
    }
    return glm::perspective(kFovY, aspect, kNearP, farPlane_);
}

// Frustum-Extraktion braucht IMMER die Standard-Perspektive ([-1,1]-Clip), sonst
// werden Near/Far-Ebenen unter Reverse-Z falsch berechnet. Gleiche fov/near/far
// ⇒ geometrisch derselbe Sichtkörper wie die Render-Projektion.
glm::mat4 Window::getFrustumProjektion() const {
    if (width <= 0 || height <= 0) {
        return glm::mat4(1.0f);
    }
    return glm::perspective(kFovY, (float)width / (float)height, kNearP, farPlane_);
}

void Window::ensureSceneFbo(int w, int h) {
    if (sceneFbo_ && sceneFboW_ == w && sceneFboH_ == h) return;
    if (!sceneFbo_)      glGenFramebuffers(1, &sceneFbo_);
    if (!sceneColorRbo_) glGenRenderbuffers(1, &sceneColorRbo_);
    if (!sceneDepthRbo_) glGenRenderbuffers(1, &sceneDepthRbo_);

    // Multisampled wie der Default-FB (gleiche Sample-Zahl → MS→MS-Blit gültig).
    glBindRenderbuffer(GL_RENDERBUFFER, sceneColorRbo_);
    glRenderbufferStorageMultisample(GL_RENDERBUFFER, kMsaaSamples, GL_SRGB8_ALPHA8, w, h);
    // 32F-Tiefe + 8-Bit-Stencil (Stencil-Test ist global an — Verhalten erhalten).
    glBindRenderbuffer(GL_RENDERBUFFER, sceneDepthRbo_);
    glRenderbufferStorageMultisample(GL_RENDERBUFFER, kMsaaSamples, GL_DEPTH32F_STENCIL8, w, h);

    glBindFramebuffer(GL_FRAMEBUFFER, sceneFbo_);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                              GL_RENDERBUFFER, sceneColorRbo_);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT,
                              GL_RENDERBUFFER, sceneDepthRbo_);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        std::cerr << "[Window] Szene-FBO unvollständig!" << std::endl;

    glBindRenderbuffer(GL_RENDERBUFFER, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    sceneFboW_ = w;
    sceneFboH_ = h;
}

void Window::beginScene() {
    render::commitReverseZ(); // Frame-Anfang: Toggle-Absicht übernehmen (s. ReverseZ.h)
    if (render::reverseZ()) {
        ensureSceneFbo(width, height);
        glBindFramebuffer(GL_FRAMEBUFFER, sceneFbo_);
        // Keep legacy world passes in their original encoded color space.
        // The glTF model pass enables sRGB conversion only for its own draws.
        glDisable(GL_FRAMEBUFFER_SRGB);
        glViewport(0, 0, width, height);
        glClipControl(GL_LOWER_LEFT, GL_ZERO_TO_ONE);
        glDepthFunc(GL_GREATER);
        glClearDepth(0.0);               // 0 = far unter Reverse-Z
        glClearColor(0.f, 0.f, 0.f, 0.f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    } else {
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glDisable(GL_FRAMEBUFFER_SRGB);
        clear();                          // exakt der bisherige Direktpfad
    }
}

void Window::endScene() {
    if (render::reverseZ()) {
        // Szenenfarbe aus dem Offscreen-FBO in den Default-FB übertragen.
        glBindFramebuffer(GL_READ_FRAMEBUFFER, sceneFbo_);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
        glBlitFramebuffer(0, 0, sceneFboW_, sceneFboH_, 0, 0, width, height,
                          GL_COLOR_BUFFER_BIT, GL_NEAREST);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        // Standard-Tiefenzustand für die Overlays (Video/ImGui) wiederherstellen.
        glClipControl(GL_LOWER_LEFT, GL_NEGATIVE_ONE_TO_ONE);
        glDepthFunc(GL_LESS);
        glClearDepth(1.0);
    }
    // Video/ImGui liefern bereits display-encoded Farben.
    glDisable(GL_FRAMEBUFFER_SRGB);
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



