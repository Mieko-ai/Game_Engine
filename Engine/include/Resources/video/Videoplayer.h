#pragma once

#include <string>
#include <vector>
#include <functional>
#include <thread>
#include <mutex>
#include <atomic>
#include <condition_variable>

extern "C" {
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libswscale/swscale.h>
#include <libswresample/swresample.h>
}

class VideoPlayer {
public:

    // ── Lifecycle ──────────────────────────────────────────────────────────
    VideoPlayer()                              = delete;
    ~VideoPlayer()                             = delete;
    VideoPlayer(const VideoPlayer&)            = delete;
    VideoPlayer& operator=(const VideoPlayer&) = delete;

    // ── Public Interface ───────────────────────────────────────────────────

    // Neue Queue starten — ersetzt vorherige
    static void queue(const std::vector<std::string>& filepaths, bool loop = false);

    // Einzelnes Video hinten anhängen (auch während Wiedergabe)
    static void queueAdd(const std::string& filepath);

    static void play();
    static void stop();

    // Loop an/aus — aktuelles Video läuft noch zu Ende
    static void setLoop(bool loop);

    static void update(float deltaTime);
    static void render();
    static bool isFinished();
    static void setOnFinished(std::function<void()> callback);

    static void shutdown();

private:

    // ── Zustände ───────────────────────────────────────────────────────────
    enum class State {
        Idle,       // nichts läuft
        Loading,    // nächstes Video lädt noch
        Playing,    // Video läuft
        Finished    // gesamte Queue fertig
    };

    // ── Interner Video-Kontext (pro Video) ─────────────────────────────────
    struct VideoContext {
        AVFormatContext*  formatCtx  = nullptr;
        AVCodecContext*   videoCtx   = nullptr;
        AVCodecContext*   audioCtx   = nullptr;
        SwsContext*       swsCtx     = nullptr;
        SwrContext*       swrCtx     = nullptr;
        AVFrame*          frame      = nullptr;
        AVFrame*          frameRGB   = nullptr;
        AVPacket*         packet     = nullptr;

        int videoStreamIdx = -1;
        int audioStreamIdx = -1;

        int     width    = 0;
        int     height   = 0;
        double  fps      = 0.0;
        double  duration = 0.0;

        bool ready = false;
    };

    // ── Queue & Zustand ────────────────────────────────────────────────────
    static std::vector<std::string>    m_filepaths;
    static std::vector<VideoContext*>  m_contexts;
    static int                         m_currentIdx;
    static State                       m_state;
    static bool                        m_loop;

    // ── Timing ─────────────────────────────────────────────────────────────
    static double m_elapsedTime;
    static double m_frameDuration;

    // ── OpenGL Ressourcen (intern, selbst verwaltet) ────────────────────────
    static unsigned int m_textureID;
    static unsigned int m_vao;
    static unsigned int m_vbo;
    static unsigned int m_shaderID;

    // ── Async Loading ──────────────────────────────────────────────────────
    static std::thread             m_loaderThread;
    static std::mutex              m_mutex;
    static std::condition_variable m_cv;
    static std::atomic<bool>       m_stopLoader;

    // ── Callback ───────────────────────────────────────────────────────────
    static std::function<void()> m_onFinished;

    // ── Fade-Out Animation ─────────────────────────────────────────────────
    static double m_fadeOutTime;
    static const double m_fadeOutDuration;

    // ── Private Methoden ───────────────────────────────────────────────────
    static void          initOpenGL();
    static void          destroyOpenGL();
    static unsigned int  compileShader(const char* vert, const char* frag);
    static VideoContext* loadVideo(const std::string& filepath);
    static void          freeContext(VideoContext* ctx);
    static bool          decodeNextFrame(VideoContext* ctx);
    static void          uploadFrame(VideoContext* ctx);
    static void          advanceQueue();
    static void          loaderThreadFunc();
};