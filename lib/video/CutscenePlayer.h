#pragma once

#include <string>
#include <vector>
#include <memory>
#include <fstream>
#include <glm/glm.hpp>
#include <glad/glad.h>

// libvpx types
typedef struct vpx_codec_ctx vpx_codec_ctx_t;
typedef struct vpx_image vpx_image_t;

/**
 * @class CutscenePlayer
 * @brief Static singleton video player using only libvpx (no FFmpeg dependency)
 *
 * Plays IVF format videos (VP8/VP9) with OpenGL rendering.
 * Uses libvpx for decoding only.
 */
class CutscenePlayer {
public:
    // ===== Initialization =====
    static bool init();
    static void shutdown();

    // ===== Playback Control =====
    static bool playCutscene(const std::string& filepath);
    static void pause();
    static void resume();
    static void stop();
    static void skip();

    // ===== Update & Render =====
    static void update(float deltaTime);
    static void render();

    // ===== Status & Queries =====
    static bool isPlaying();
    static bool isFinished();
    static float getCurrentTime();
    static float getDuration();
    static GLuint getTexture();
    static int getWidth();
    static int getHeight();

    // ===== Configuration =====
    static void setVolume(float volume);
    static float getVolume();
    static void setSkipAllowed(bool allow);
    static bool isSkipAllowed();
    static void setOnFinishCallback(void (*callback)());

    // ===== Advanced =====
    static void seek(float timeSeconds);
    static bool reloadShader();
    static std::string getLastError();

private:
    CutscenePlayer() = delete;
    ~CutscenePlayer() = delete;

    // Internal helpers
    static bool createTexture(int width, int height);
    static void cleanupTexture();
    static bool createQuad();
    static bool compileShader();
    static void decodeFrame(int frameIndex);
    static void convertYCbCrToRGB();
    static void updateTexture(const uint8_t* frameData);

    // ===== Static Members =====

    // Video state
    static bool initialized;
    static bool videoLoaded;
    static bool isPlayingFlag;
    static bool isPaused;
    static bool finished;
    static float currentTime;
    static float videoDuration;
    static float playbackSpeed;

    // Video file and frames
    static std::ifstream* videoFile;
    static std::vector<std::vector<uint8_t>> frameData;
    static int currentFrameIndex;

    // libvpx codec context
    static vpx_codec_ctx_t vpxCodec;
    static vpx_image_t* vpxImage;
    static uint8_t* rgbBuffer;

    // OpenGL resources
    static GLuint texture;
    static GLuint quadVAO;
    static GLuint quadVBO;
    static GLuint shaderProgram;
    static GLuint vertexShader;
    static GLuint fragmentShader;

    // Video properties
    static int videoWidth;
    static int videoHeight;
    static float frameRate;
    static float timePerFrame;
    static int totalFrames;
    static int currentFrame;

    // Configuration
    static float volume;
    static bool skipAllowed;
    static void (*onFinishCallback)();
    static std::string lastError;

    // Shaders
    static const char* vertexShaderSource;
    static const char* fragmentShaderSource;
};

// ===== Helper Functions =====

inline bool isCutscenePlaying() {
    return CutscenePlayer::isPlaying();
}

inline bool isCutsceneFinished() {
    return CutscenePlayer::isFinished();
}