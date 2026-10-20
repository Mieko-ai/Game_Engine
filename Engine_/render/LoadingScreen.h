#pragma once

#include "core/FrameLimiter.h"
#include "render/Window.h"

#include <functional>
#include <string>

struct LoadingScreenBar {
    float x;
    float y;
};
class LoadingScreen {
public:
    LoadingScreen(const std::string& texturePathLoadingScreen,
                  const std::string& texturePathLoadingBar,
                  Window& window);
    ~LoadingScreen();

    LoadingScreen(const LoadingScreen&) = delete;
    LoadingScreen& operator=(const LoadingScreen&) = delete;

    void drawLoadingScreen(unsigned int shader, unsigned int vao,
                           unsigned int backgroundTexture, LoadingScreenBar loadingScreenBar );

    // Rendert den Ladebildschirm auf dem Render-Thread, solange der Callback true liefert.
    void loadingScreen(
            const std::function<bool()>& isLoadingScreen,
            const std::function<LoadingScreenBar()>& loadingBar);
private:
    bool loadTexture2D(const std::string& path, unsigned int& texture,
                       int& width, int& height);

    FrameLimiter limiter;
    Window& window;
    unsigned int shaderProgram{0};
    unsigned int vao{0};
    unsigned int vbo{0};
    unsigned int backgroundTexture{0};
    unsigned int loadingBarTexture{0};
    int loadingBarWidth{0};
    int loadingBarHeight{0};
};
