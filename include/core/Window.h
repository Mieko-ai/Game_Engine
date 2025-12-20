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

    glm::mat4 getProjektion() const;


    // Vollbild umschalten
    void setFullscreen(bool enable);
    bool isFullscreen() const;

    // NEU: statischer Helfer, falls du nur das GLFWwindow hast
    static glm::mat4 getProjectionFor(GLFWwindow* win);

private:
    GLFWwindow* window {nullptr};
    int width  {0};
    int height {0};
    std::string title;

    // Zustände für Vollbildumschaltung
    bool fullscreen = false;
    int prevX = 0, prevY = 0;
    int prevW = 0, prevH = 0;

    // Wird als Callback registriert
    static void framebufferSizeCallback(GLFWwindow* win, int w, int h);
};
