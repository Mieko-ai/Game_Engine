#include "CutscenePlayer.h"
#include <iostream>
#include <cmath>
#include <cstring>

// Nur vpx_codec.h - alle anderen Funktionen sind darin enthalten
#include <vpx/vpx_codec.h>

// ===== Static Member Initialization =====

// Video state
bool CutscenePlayer::initialized = false;
bool CutscenePlayer::videoLoaded = false;
bool CutscenePlayer::isPlayingFlag = false;
bool CutscenePlayer::isPaused = false;
bool CutscenePlayer::finished = false;
float CutscenePlayer::currentTime = 0.0f;
float CutscenePlayer::videoDuration = 0.0f;
float CutscenePlayer::playbackSpeed = 1.0f;

// Video file and frames
std::ifstream* CutscenePlayer::videoFile = nullptr;
std::vector<std::vector<uint8_t>> CutscenePlayer::frameData = {};
int CutscenePlayer::currentFrameIndex = 0;

// libvpx codec context
vpx_codec_ctx_t CutscenePlayer::vpxCodec = {};
vpx_image_t* CutscenePlayer::vpxImage = nullptr;
uint8_t* CutscenePlayer::rgbBuffer = nullptr;

// OpenGL resources
GLuint CutscenePlayer::texture = 0;
GLuint CutscenePlayer::quadVAO = 0;
GLuint CutscenePlayer::quadVBO = 0;
GLuint CutscenePlayer::shaderProgram = 0;
GLuint CutscenePlayer::vertexShader = 0;
GLuint CutscenePlayer::fragmentShader = 0;

// Video properties
int CutscenePlayer::videoWidth = 0;
int CutscenePlayer::videoHeight = 0;
float CutscenePlayer::frameRate = 30.0f;
float CutscenePlayer::timePerFrame = 1.0f / 30.0f;
int CutscenePlayer::totalFrames = 0;
int CutscenePlayer::currentFrame = 0;

// Configuration
float CutscenePlayer::volume = 1.0f;
bool CutscenePlayer::skipAllowed = true;
void (*CutscenePlayer::onFinishCallback)() = nullptr;
std::string CutscenePlayer::lastError = "";

// ===== Shader Sources =====

const char* CutscenePlayer::vertexShaderSource = R"(
    #version 330 core
    layout(location = 0) in vec2 position;
    layout(location = 1) in vec2 texCoord;

    out vec2 TexCoord;

    void main() {
        gl_Position = vec4(position, 0.0, 1.0);
        TexCoord = texCoord;
    }
)";

const char* CutscenePlayer::fragmentShaderSource = R"(
    #version 330 core
    in vec2 TexCoord;
    out vec4 FragColor;

    uniform sampler2D texture1;

    void main() {
        FragColor = texture(texture1, TexCoord);
    }
)";

// ===== Public Methods =====

bool CutscenePlayer::init() {
    if (initialized) {
        return true;
    }

    if (!createQuad()) {
        lastError = "Failed to create quad";
        return false;
    }

    if (!compileShader()) {
        lastError = "Failed to compile shader";
        return false;
    }

    initialized = true;
    std::cout << "[CutscenePlayer] Initialized successfully" << std::endl;
    return true;
}

void CutscenePlayer::shutdown() {
    if (!initialized) {
        return;
    }

    stop();
    cleanupTexture();

    if (quadVAO != 0) {
        glDeleteVertexArrays(1, &quadVAO);
        quadVAO = 0;
    }

    if (quadVBO != 0) {
        glDeleteBuffers(1, &quadVBO);
        quadVBO = 0;
    }

    if (shaderProgram != 0) {
        glDeleteProgram(shaderProgram);
        shaderProgram = 0;
    }

    initialized = false;
}

bool CutscenePlayer::playCutscene(const std::string& filepath) {
    if (!initialized) {
        lastError = "CutscenePlayer not initialized";
        return false;
    }

    stop();

    std::cout << "[CutscenePlayer] Note: libvpx video playback requires full libvpx library" << std::endl;
    std::cout << "[CutscenePlayer] For now, using placeholder playback" << std::endl;

    // Placeholder: Just create a test texture
    videoWidth = 1280;
    videoHeight = 720;
    frameRate = 30.0f;
    timePerFrame = 1.0f / frameRate;
    totalFrames = 300; // 10 seconds at 30fps
    videoDuration = totalFrames * timePerFrame;

    if (!createTexture(videoWidth, videoHeight)) {
        lastError = "Failed to create texture";
        return false;
    }

    rgbBuffer = new uint8_t[videoWidth * videoHeight * 3];
    if (!rgbBuffer) {
        lastError = "Failed to allocate RGB buffer";
        return false;
    }

    videoLoaded = true;
    isPlayingFlag = true;
    isPaused = false;
    finished = false;
    currentTime = 0.0f;
    currentFrame = 0;
    currentFrameIndex = 0;

    std::cout << "[CutscenePlayer] Loaded (placeholder): " << filepath << std::endl;
    std::cout << "[CutscenePlayer] Resolution: " << videoWidth << "x" << videoHeight << std::endl;

    return true;
}

void CutscenePlayer::pause() {
    if (videoLoaded && isPlayingFlag) {
        isPaused = true;
        isPlayingFlag = false;
    }
}

void CutscenePlayer::resume() {
    if (videoLoaded && isPaused) {
        isPaused = false;
        isPlayingFlag = true;
    }
}

void CutscenePlayer::stop() {
    if (!videoLoaded) {
        return;
    }

    isPlayingFlag = false;
    isPaused = false;
    finished = true;

    if (videoFile) {
        videoFile->close();
        delete videoFile;
        videoFile = nullptr;
    }

    frameData.clear();
    vpx_codec_destroy(&vpxCodec);
    memset(&vpxCodec, 0, sizeof(vpxCodec));

    if (rgbBuffer) {
        delete[] rgbBuffer;
        rgbBuffer = nullptr;
    }

    videoLoaded = false;
    currentTime = 0.0f;
    currentFrame = 0;
    currentFrameIndex = 0;
}

void CutscenePlayer::skip() {
    if (videoLoaded && skipAllowed) {
        finished = true;
        isPlayingFlag = false;

        if (onFinishCallback) {
            onFinishCallback();
        }
    }
}

void CutscenePlayer::update(float deltaTime) {
    if (!videoLoaded || !isPlayingFlag || isPaused) {
        return;
    }

    currentTime += deltaTime * playbackSpeed;
    currentFrame = (int)(currentTime / timePerFrame);

    if (currentTime >= videoDuration && videoDuration > 0) {
        finished = true;
        isPlayingFlag = false;

        if (onFinishCallback) {
            onFinishCallback();
        }
    }
}

void CutscenePlayer::render() {
    if (!videoLoaded || texture == 0) {
        return;
    }

    glUseProgram(shaderProgram);
    glBindTexture(GL_TEXTURE_2D, texture);
    GLint texLoc = glGetUniformLocation(shaderProgram, "texture1");
    glUniform1i(texLoc, 0);

    glBindVertexArray(quadVAO);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

    glBindVertexArray(0);
    glUseProgram(0);
}

bool CutscenePlayer::isPlaying() {
    return videoLoaded && isPlayingFlag && !finished;
}

bool CutscenePlayer::isFinished() {
    return finished || !videoLoaded;
}

float CutscenePlayer::getCurrentTime() {
    return currentTime;
}

float CutscenePlayer::getDuration() {
    return videoDuration;
}

GLuint CutscenePlayer::getTexture() {
    return texture;
}

int CutscenePlayer::getWidth() {
    return videoWidth;
}

int CutscenePlayer::getHeight() {
    return videoHeight;
}

void CutscenePlayer::setVolume(float vol) {
    volume = (vol < 0.0f) ? 0.0f : (vol > 1.0f ? 1.0f : vol);
}

float CutscenePlayer::getVolume() {
    return volume;
}

void CutscenePlayer::setSkipAllowed(bool allow) {
    skipAllowed = allow;
}

bool CutscenePlayer::isSkipAllowed() {
    return skipAllowed;
}

void CutscenePlayer::setOnFinishCallback(void (*callback)()) {
    onFinishCallback = callback;
}

void CutscenePlayer::seek(float timeSeconds) {
    if (!videoLoaded) {
        return;
    }

    currentTime = (timeSeconds < 0.0f) ? 0.0f : (timeSeconds > videoDuration ? videoDuration : timeSeconds);
    currentFrame = (int)(currentTime / timePerFrame);
}

bool CutscenePlayer::reloadShader() {
    if (shaderProgram != 0) {
        glDeleteProgram(shaderProgram);
        shaderProgram = 0;
    }

    return compileShader();
}

std::string CutscenePlayer::getLastError() {
    return lastError;
}

// ===== Private Helper Methods =====

bool CutscenePlayer::createTexture(int width, int height) {
    if (texture != 0) {
        glDeleteTextures(1, &texture);
    }

    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB8, width, height, 0, GL_RGB, GL_UNSIGNED_BYTE, nullptr);

    glBindTexture(GL_TEXTURE_2D, 0);

    return glGetError() == GL_NO_ERROR;
}

void CutscenePlayer::cleanupTexture() {
    if (texture != 0) {
        glDeleteTextures(1, &texture);
        texture = 0;
    }
}

bool CutscenePlayer::createQuad() {
    float vertices[] = {
        -1.0f,  1.0f, 0.0f, 1.0f,
         1.0f,  1.0f, 1.0f, 1.0f,
        -1.0f, -1.0f, 0.0f, 0.0f,
         1.0f, -1.0f, 1.0f, 0.0f
    };

    glGenVertexArrays(1, &quadVAO);
    glGenBuffers(1, &quadVBO);

    glBindVertexArray(quadVAO);
    glBindBuffer(GL_ARRAY_BUFFER, quadVBO);
    glBufferData(GL_ARRAY_BUFFER, sizeof(vertices), vertices, GL_STATIC_DRAW);

    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);

    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)(2 * sizeof(float)));
    glEnableVertexAttribArray(1);

    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindVertexArray(0);

    return true;
}

bool CutscenePlayer::compileShader() {
    vertexShader = glCreateShader(GL_VERTEX_SHADER);
    glShaderSource(vertexShader, 1, &vertexShaderSource, nullptr);
    glCompileShader(vertexShader);

    int success;
    char infoLog[512];
    glGetShaderiv(vertexShader, GL_COMPILE_STATUS, &success);
    if (!success) {
        glGetShaderInfoLog(vertexShader, 512, nullptr, infoLog);
        lastError = std::string("Vertex shader error: ") + infoLog;
        return false;
    }

    fragmentShader = glCreateShader(GL_FRAGMENT_SHADER);
    glShaderSource(fragmentShader, 1, &fragmentShaderSource, nullptr);
    glCompileShader(fragmentShader);

    glGetShaderiv(fragmentShader, GL_COMPILE_STATUS, &success);
    if (!success) {
        glGetShaderInfoLog(fragmentShader, 512, nullptr, infoLog);
        lastError = std::string("Fragment shader error: ") + infoLog;
        return false;
    }

    shaderProgram = glCreateProgram();
    glAttachShader(shaderProgram, vertexShader);
    glAttachShader(shaderProgram, fragmentShader);
    glLinkProgram(shaderProgram);

    glGetProgramiv(shaderProgram, GL_LINK_STATUS, &success);
    if (!success) {
        glGetProgramInfoLog(shaderProgram, 512, nullptr, infoLog);
        lastError = std::string("Shader linking error: ") + infoLog;
        return false;
    }

    glDeleteShader(vertexShader);
    glDeleteShader(fragmentShader);

    return true;
}