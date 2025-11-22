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

    // NEU: statischer Helfer, falls du nur das GLFWwindow hast
    static glm::mat4 getProjectionFor(GLFWwindow* win);

private:
    GLFWwindow* window {nullptr};
    int width  {0};
    int height {0};
    std::string title;

    // Resizing is tracked via callbacks, the viewport is applied in the render thread
    bool viewportDirty {false};
    int pendingWidth {0};
    int pendingHeight {0};

    // Wird als Callback registriert
    static void framebufferSizeCallback(GLFWwindow* win, int w, int h);
};
