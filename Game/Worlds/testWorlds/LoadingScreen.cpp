#include "LoadingScreen.h"

#include <glad/glad.h>
#include "stb_image.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
const char* vertexShaderSource =
    "#version 330 core\n"
    "layout(location = 0) in vec2 aCorner;\n"
    "layout(location = 1) in vec2 aUV;\n"
    "uniform vec4 uRect;\n"
    "uniform vec2 uScreenSize;\n"
    "out vec2 uv;\n"
    "void main() {\n"
    "    vec2 pixel = uRect.xy + aCorner * uRect.zw;\n"
    "    vec2 ndc = vec2(2.0 * pixel.x / uScreenSize.x - 1.0,\n"
    "                   1.0 - 2.0 * pixel.y / uScreenSize.y);\n"
    "    uv = aUV;\n"
    "    gl_Position = vec4(ndc, 0.0, 1.0);\n"
    "}\n";

const char* fragmentShaderSource =
    "#version 330 core\n"
    "in vec2 uv;\n"
    "out vec4 color;\n"
    "uniform sampler2D uBackground;\n"
    "uniform bool uDrawImage;\n"
    "uniform vec4 uColor;\n"
    "void main() {\n"
    "    color = uDrawImage ? texture(uBackground, uv) : uColor;\n"
    "}\n";

GLuint compileShader(GLenum type, const char* source, const char* label) {
    const GLuint shader = glCreateShader(type);
    if (shader == 0) {
        throw std::runtime_error(std::string("Konnte ") + label + "-Shader nicht erstellen.");
    }

    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);

    GLint success = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &success);
    if (success != GL_TRUE) {
        GLchar infoLog[1024]{};
        glGetShaderInfoLog(shader, sizeof(infoLog), nullptr, infoLog);
        std::cerr << "ERROR::SHADER::" << label << "::COMPILATION_FAILED\n"
                  << infoLog << '\n';
        glDeleteShader(shader);
        throw std::runtime_error(std::string(label) + "-Shader konnte nicht kompiliert werden.");
    }

    return shader;
}
} // namespace

LoadingScreen::LoadingScreen(const std::string& texturePathLoadingScreen,
                             const std::string& texturePathLoadingBar,
                             Window& window)
    : limiter(60.0), window(window) {
    int backgroundWidth = 0;
    int backgroundHeight = 0;
    if (!loadTexture2D(texturePathLoadingScreen, backgroundTexture,
                       backgroundWidth, backgroundHeight)) {
        throw std::runtime_error("LoadingScreen-Hintergrundtextur konnte nicht geladen werden.");
    }

    if (!loadTexture2D(texturePathLoadingBar, loadingBarTexture,
                       loadingBarWidth, loadingBarHeight)) {
        glDeleteTextures(1, &backgroundTexture);
        backgroundTexture = 0;
        throw std::runtime_error("LoadingScreen-Ladebalkentextur konnte nicht geladen werden.");
    }

    GLuint vertexShader = 0;
    GLuint fragmentShader = 0;
    try {
        vertexShader = compileShader(GL_VERTEX_SHADER, vertexShaderSource, "VERTEX");
        fragmentShader = compileShader(GL_FRAGMENT_SHADER, fragmentShaderSource, "FRAGMENT");

        shaderProgram = glCreateProgram();
        if (shaderProgram == 0) {
            throw std::runtime_error("Konnte das LoadingScreen-Shaderprogramm nicht erstellen.");
        }

        glAttachShader(shaderProgram, vertexShader);
        glAttachShader(shaderProgram, fragmentShader);
        glLinkProgram(shaderProgram);

        GLint success = GL_FALSE;
        glGetProgramiv(shaderProgram, GL_LINK_STATUS, &success);
        if (success != GL_TRUE) {
            GLchar infoLog[1024]{};
            glGetProgramInfoLog(shaderProgram, sizeof(infoLog), nullptr, infoLog);
            std::cerr << "ERROR::SHADER::PROGRAM::LINKING_FAILED\n" << infoLog << '\n';
            throw std::runtime_error("LoadingScreen-Shaderprogramm konnte nicht gelinkt werden.");
        }

        glDeleteShader(vertexShader);
        glDeleteShader(fragmentShader);
        vertexShader = 0;
        fragmentShader = 0;
    } catch (...) {
        if (vertexShader != 0) glDeleteShader(vertexShader);
        if (fragmentShader != 0) glDeleteShader(fragmentShader);
        if (shaderProgram != 0) {
            glDeleteProgram(shaderProgram);
            shaderProgram = 0;
        }
        glDeleteTextures(1, &backgroundTexture);
        glDeleteTextures(1, &loadingBarTexture);
        backgroundTexture = 0;
        loadingBarTexture = 0;
        throw;
    }

    constexpr float vertices[] = {
        // x, y, u, v
        0.0f, 0.0f, 0.0f, 0.0f,
        1.0f, 0.0f, 1.0f, 0.0f,
        1.0f, 1.0f, 1.0f, 1.0f,
        0.0f, 0.0f, 0.0f, 0.0f,
        1.0f, 1.0f, 1.0f, 1.0f,
        0.0f, 1.0f, 0.0f, 1.0f
    };

    glGenVertexArrays(1, &vao);
    glGenBuffers(1, &vbo);
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(vertices), vertices, GL_STATIC_DRAW);

    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), nullptr);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float),
                          reinterpret_cast<void*>(2 * sizeof(float)));
    glEnableVertexAttribArray(1);

    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindVertexArray(0);
}

LoadingScreen::~LoadingScreen() {
    if (vbo != 0) glDeleteBuffers(1, &vbo);
    if (vao != 0) glDeleteVertexArrays(1, &vao);
    if (backgroundTexture != 0) glDeleteTextures(1, &backgroundTexture);
    if (loadingBarTexture != 0) glDeleteTextures(1, &loadingBarTexture);
    if (shaderProgram != 0) glDeleteProgram(shaderProgram);
}

bool LoadingScreen::loadTexture2D(const std::string& path, unsigned int& texture,
                                  int& width, int& height) {
    int sourceChannels = 0;
    unsigned char* pixels = stbi_load(path.c_str(), &width, &height,
                                      &sourceChannels, STBI_rgb_alpha);
    if (pixels == nullptr) {
        const char* reason = stbi_failure_reason();
        std::cerr << "LoadingScreen: Textur konnte nicht geladen werden: " << path;
        if (reason != nullptr) std::cerr << " (" << reason << ')';
        std::cerr << '\n';
        width = 0;
        height = 0;
        return false;
    }

    GLint previousTexture = 0;
    GLint previousUnpackAlignment = 4;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &previousTexture);
    glGetIntegerv(GL_UNPACK_ALIGNMENT, &previousUnpackAlignment);

    glGenTextures(1, &texture);
    if (texture == 0) {
        stbi_image_free(pixels);
        width = 0;
        height = 0;
        return false;
    }

    glBindTexture(GL_TEXTURE_2D, texture);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0,
                 GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

    stbi_image_free(pixels);
    glPixelStorei(GL_UNPACK_ALIGNMENT, previousUnpackAlignment);
    glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(previousTexture));
    return true;
}

void LoadingScreen::drawLoadingScreen(unsigned int shader, unsigned int vao,
                                      unsigned int backgroundTexture, LoadingScreenBar loadingScreenBar) {
    if (shader == 0 || vao == 0 || backgroundTexture == 0 || loadingBarTexture == 0) return;

    GLint previousProgram = 0;
    GLint previousVertexArray = 0;
    GLint previousActiveTexture = GL_TEXTURE0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &previousProgram);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &previousVertexArray);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &previousActiveTexture);

    glActiveTexture(GL_TEXTURE0);
    GLint previousTexture = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &previousTexture);

    const GLboolean depthWasEnabled = glIsEnabled(GL_DEPTH_TEST);
    const GLboolean blendWasEnabled = glIsEnabled(GL_BLEND);
    GLint previousBlendSrcRgb = GL_ONE;
    GLint previousBlendDstRgb = GL_ZERO;
    GLint previousBlendSrcAlpha = GL_ONE;
    GLint previousBlendDstAlpha = GL_ZERO;
    glGetIntegerv(GL_BLEND_SRC_RGB, &previousBlendSrcRgb);
    glGetIntegerv(GL_BLEND_DST_RGB, &previousBlendDstRgb);
    glGetIntegerv(GL_BLEND_SRC_ALPHA, &previousBlendSrcAlpha);
    glGetIntegerv(GL_BLEND_DST_ALPHA, &previousBlendDstAlpha);

    const auto restoreState = [&]() {
        glBindVertexArray(static_cast<GLuint>(previousVertexArray));
        glUseProgram(static_cast<GLuint>(previousProgram));
        glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(previousTexture));
        glActiveTexture(static_cast<GLenum>(previousActiveTexture));
        glBlendFuncSeparate(static_cast<GLenum>(previousBlendSrcRgb),
                            static_cast<GLenum>(previousBlendDstRgb),
                            static_cast<GLenum>(previousBlendSrcAlpha),
                            static_cast<GLenum>(previousBlendDstAlpha));
        if (blendWasEnabled) glEnable(GL_BLEND);
        else glDisable(GL_BLEND);
        if (depthWasEnabled) glEnable(GL_DEPTH_TEST);
        else glDisable(GL_DEPTH_TEST);
    };

    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glUseProgram(shader);
    glBindVertexArray(vao);

    int screenWidth = 0;
    int screenHeight = 0;
    glfwGetFramebufferSize(window.getGLFWwindow(), &screenWidth, &screenHeight);
    if (screenWidth <= 0 || screenHeight <= 0) {
        restoreState();
        return;
    }

    const GLint rectLocation = glGetUniformLocation(shader, "uRect");
    const GLint screenSizeLocation = glGetUniformLocation(shader, "uScreenSize");
    const GLint drawImageLocation = glGetUniformLocation(shader, "uDrawImage");
    const GLint samplerLocation = glGetUniformLocation(shader, "uBackground");
    const GLint vColorLocation = glGetUniformLocation(shader, "uColor");

    glUniform4f(vColorLocation, 1.0f, 1.0f,1.0f, 1.0f);

    glUniform2f(screenSizeLocation, static_cast<float>(screenWidth),
                static_cast<float>(screenHeight));
    glUniform1i(samplerLocation, 0);

//------------------------
    constexpr float desiredBarHeight = 128.0f;
    float barHeight = std::min(desiredBarHeight, static_cast<float>(screenHeight));
    float barWidth = barHeight * static_cast<float>(loadingBarWidth) /
                     static_cast<float>(loadingBarHeight);
    if (barWidth > static_cast<float>(screenWidth)) {
        const float scale = static_cast<float>(screenWidth) / barWidth;
        barWidth *= scale;
        barHeight *= scale;
    }

    const float maxX = std::max(0.0f, static_cast<float>(screenWidth) - barWidth);
    const float nx = std::clamp(loadingScreenBar.x, 0.0f, 1.0f);
    const float ny = std::clamp(loadingScreenBar.y, 0.0f, 1.0f);

    const float x = nx * std::max(0.0f, screenWidth  - barWidth);
    const float y = ny * std::max(0.0f, screenHeight - barHeight);
    glUniform1i(drawImageLocation, GL_FALSE);

    glBindTexture(GL_TEXTURE_2D, loadingBarTexture);
    glUniform4f(rectLocation, 0, y, barWidth + x, barHeight);
  //  glUniform4f(rectLocation, x, y, barWidth, barHeight);

    glDrawArrays(GL_TRIANGLES, 0, 6);
    //-----------------------
    glUniform1i(drawImageLocation, GL_TRUE);

    glBindTexture(GL_TEXTURE_2D, backgroundTexture);
    glUniform4f(rectLocation, 0.0f, 0.0f,
                static_cast<float>(screenWidth), static_cast<float>(screenHeight));
    glDrawArrays(GL_TRIANGLES, 0, 6);

    restoreState();
}

void LoadingScreen::loadingScreen(const std::function<bool()> &isLoadingScreen, const std::function<LoadingScreenBar()> &loadingBar) {
    if (!isLoadingScreen) return;




    while (!window.shouldClose() && isLoadingScreen()) {
        window.processInput();
        if (window.shouldClose()) break;

        window.clear();
        const LoadingScreenBar bar = loadingBar();
        drawLoadingScreen(shaderProgram, vao, backgroundTexture, bar);
        window.swapBuffers();
        limiter.wait();
    }
}
