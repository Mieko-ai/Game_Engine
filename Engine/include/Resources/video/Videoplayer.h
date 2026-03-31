#pragma once
#include <vector>
#include <string>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <atomic>
#include <functional>

extern "C" {
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libswscale/swscale.h>
}

class VideoPlayer {
public:
    // =========================================================
    // Public API — backward compatible
    // Alle Methoden bekommen slot = 0 als Default → bestehende
    // Aufrufe ohne Argument funktionieren unverändert.
    // queue() gibt jetzt den Slot-Index zurück (war void).
    // =========================================================
    static int  queue(const std::vector<std::string>& filepaths, bool loop = false, int slot = -1);
    static void queueAdd(const std::string& filepath, int slot = 0);
    static void play(int slot = 0);
    static void stop(int slot = 0);
    static void reset(int slot = 0); // stoppt + seeked auf Frame 0, behält Dateien
    static void setLoop(bool loop, int slot = 0);
    static void update(float deltaTime, int slot = 0);
    static void render(int slot = 0);
    static bool isFinished(int slot = 0);
    static bool isPlaying(int slot = 0);
    static void setOnFinished(std::function<void()> callback, int slot = 0);
    static void updateAll(float deltaTime);
    static void renderAll();
    static void shutdown(); // beendet alle Slots

private:
    // =========================================================
    // Interne Typen
    // =========================================================
    enum class State { Idle, Loading, Playing, Finished };

    struct VideoContext {
        AVFormatContext* formatCtx     = nullptr;
        AVCodecContext*  videoCtx      = nullptr;
        AVCodecContext*  audioCtx      = nullptr;
        SwsContext*      swsCtx        = nullptr;
        AVFrame*         frame         = nullptr;
        AVFrame*         frameRGB      = nullptr;
        AVPacket*        packet        = nullptr;
        int  videoStreamIdx = -1;
        int  audioStreamIdx = -1;
        int  width  = 0;
        int  height = 0;
        double fps      = 30.0;
        double duration = 0.0;
        bool ready = false;
    };

    // Pro-Video-Zustand — auf dem Heap (nicht kopierbar wegen mutex/thread)
    struct PlaybackSlot {
        std::vector<std::string>    filepaths;
        std::vector<VideoContext*>  contexts;
        int    currentIdx    = -1;
        State  state         = State::Idle;
        bool   loop          = false;

        double elapsedTime   = 0.0;
        double frameDuration = 0.0;
        double fadeOutTime   = 0.0;
        bool   needsSeek     = false; // gesetzt vom anderen Thread, ausgeführt auf Render-Thread
        bool   hasFrame      = false; // true nach erstem uploadFrame → letzter Frame bleibt bei Queue-Übergang sichtbar

        unsigned int textureID = 0; // jeder Slot hat eigene Textur

        std::thread             loaderThread;
        std::mutex              mutex;
        std::condition_variable cv;
        std::atomic<bool>       stopLoader { false };

        std::function<void()>   onFinished;

        PlaybackSlot()                             = default;
        ~PlaybackSlot()                            = default;
        PlaybackSlot(const PlaybackSlot&)          = delete;
        PlaybackSlot& operator=(const PlaybackSlot&) = delete;
    };

    // =========================================================
    // Geteilte GL-Ressourcen (ein Quad, ein Shader für alle Slots)
    // =========================================================
    static unsigned int m_vao;
    static unsigned int m_vbo;
    static unsigned int m_shaderID;
    static bool         m_glInitialized;

    // =========================================================
    // Slot-Verwaltung
    // =========================================================
    static constexpr int          MAX_SLOTS = 8;
    static std::vector<PlaybackSlot*> m_slots;
    static std::mutex             m_slotsMutex;

    static constexpr double FADE_OUT_DURATION = 1.0;

    static PlaybackSlot* getOrCreateSlot(int slot);
    static PlaybackSlot* getSlot(int slot); // nullptr wenn nicht vorhanden

    // =========================================================
    // Private — OpenGL
    // =========================================================
    static void         initSharedGL();
    static void         destroySharedGL();
    static void         initSlotTexture(PlaybackSlot* s);
    static void         destroySlotTexture(PlaybackSlot* s);
    static unsigned int compileShader(const char* vert, const char* frag);

    // =========================================================
    // Private — FFmpeg
    // =========================================================
    static VideoContext* loadVideo(const std::string& filepath);
    static void          freeContext(VideoContext* ctx);
    static bool          decodeNextFrame(VideoContext* ctx);
    static void          uploadFrame(VideoContext* ctx, unsigned int textureID);

    // =========================================================
    // Private — Logik
    // =========================================================
    static void advanceQueue(PlaybackSlot* s);
    static void loaderThreadFunc(PlaybackSlot* s);
};