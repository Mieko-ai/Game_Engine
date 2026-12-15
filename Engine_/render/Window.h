// Window.h
#pragma once
#include <string>
#include <GLFW/glfw3.h>
#include <glm/mat4x4.hpp>


class Window {
public:
    Window(int width, int height, const std::string& title);
    ~Window();

    bool init();
    bool shouldClose() const;
    void processInput();
    void swapBuffers();
    void terminate();

    int  getWidth()  const { return width; }
    int  getHeight() const { return height; }
    void draw(unsigned int vao, int indices);
    GLFWwindow* getGLFWwindow() const { return window; }

    // Render-Projektion: Reverse-Z (near→1, far→0) wenn render::reverseZ() an,
    // sonst Standard-Perspektive. Speist Shader-uViewProj + Tiefe.
    glm::mat4 getProjektion() const;
    // IMMER Standard-Perspektive — nur für die Frustum-Ebenen-Extraktion
    // (Gribb-Hartmann setzt die [-1,1]-Clip-Konvention voraus; unter Reverse-Z
    // wären die Near/Far-Ebenen sonst falsch). Geometrie = gleicher Sichtkörper.
    glm::mat4 getFrustumProjektion() const;

    // Szene-Pass-Rahmen (Reverse-Z): beginScene bindet bei aktivem Reverse-Z das
    // Offscreen-FBO (32F-Tiefe) und setzt Clip/Depth-Func/Clear-Depth invertiert,
    // sonst den Default-FB im Standardzustand; endScene blittet die Szenenfarbe in
    // den Default-FB zurück und stellt den Standardzustand für Overlays (Video/
    // ImGui) wieder her. AUS ⇒ exakt der bisherige Direkt-in-Default-FB-Pfad.
    void beginScene();
    void endScene();
    bool hasSrgbDefaultFramebuffer() const { return srgbDefaultFramebuffer_; }
    // Nur vom Thread mit aktuellem GL-Kontext aufrufen (Render-/Main-Thread).
    void setVSync(bool enable) { glfwSwapInterval(enable ? 1 : 0); }

    // Far plane (Render Distance). Wird z.B. von WorldBase aus der Chunk-
    // Render-Distance gesetzt, damit entfernte Chunks nicht weggeclippt werden.
    void  setFarPlane(float f) { farPlane_ = f; }
    float getFarPlane() const  { return farPlane_; }


    // Vollbild umschalten
    void setFullscreen(bool enable);
    bool isFullscreen() const;

    void clear();



private:
    GLFWwindow* window {nullptr};
    bool srgbDefaultFramebuffer_ = false;
    int width  {0};
    int height {0};
    std::string title;

    // Zustände für Vollbildumschaltung
    bool fullscreen = false;
    int prevX = 0, prevY = 0;
    int prevW = 0, prevH = 0;

    float farPlane_ = 110.0f;

    // Offscreen-Szene-FBO für Reverse-Z (32F-Tiefe garantiert; der Default-FB
    // liefert nur Fixpunkt). Renderbuffer (Color RGBA8 + Depth32F), fenstergroß,
    // bei Größenänderung neu angelegt. 0 = noch nicht erzeugt.
    unsigned sceneFbo_       = 0;
    unsigned sceneColorRbo_  = 0;
    unsigned sceneDepthRbo_  = 0;
    int      sceneFboW_      = 0;
    int      sceneFboH_      = 0;
    void ensureSceneFbo(int w, int h);

    // Wird als Callback registriert
    static void framebufferSizeCallback(GLFWwindow* win, int w, int h);

};
