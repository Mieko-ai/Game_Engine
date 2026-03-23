#include "../../../include/Resources/video/VideoPlayer.h"
#include <glad/glad.h>
#include <cstring>
#include <stdexcept>
#include <libavutil/imgutils.h>

// =========================================================
// Static Member Definitionen
// =========================================================

std::vector<std::string>                 VideoPlayer::m_filepaths;
std::vector<VideoPlayer::VideoContext*>  VideoPlayer::m_contexts;
int                                      VideoPlayer::m_currentIdx   = -1;
VideoPlayer::State                       VideoPlayer::m_state        = VideoPlayer::State::Idle;
bool                                     VideoPlayer::m_loop         = false;

double                                   VideoPlayer::m_elapsedTime  = 0.0;
double                                   VideoPlayer::m_frameDuration = 0.0;

unsigned int                             VideoPlayer::m_textureID    = 0;
unsigned int                             VideoPlayer::m_vao          = 0;
unsigned int                             VideoPlayer::m_vbo          = 0;
unsigned int                             VideoPlayer::m_shaderID     = 0;

std::thread                              VideoPlayer::m_loaderThread;
std::mutex                               VideoPlayer::m_mutex;
std::condition_variable                  VideoPlayer::m_cv;
std::atomic<bool>                        VideoPlayer::m_stopLoader   { false };

std::function<void()>                    VideoPlayer::m_onFinished;

// NEU: Fade-Out Animation
double                                   VideoPlayer::m_fadeOutTime  = 0.0;
const double                             VideoPlayer::m_fadeOutDuration = 1.0; // 1 Sekunde Fade-Out

// =========================================================
// Shader Quellcode (mit Alpha-Support für Fade-Out)
// =========================================================

static const char* VERT_SRC = R"(
#version 330 core
layout(location = 0) in vec2 aPos;
layout(location = 1) in vec2 aUV;
out vec2 vUV;
void main() {
    vUV         = aUV;
    gl_Position = vec4(aPos, 0.0, 1.0);
}
)";

static const char* FRAG_SRC = R"(
#version 330 core
in  vec2      vUV;
out vec4      FragColor;
uniform sampler2D uTexture;
uniform float uAlpha;
void main() {
    vec4 texColor = texture(uTexture, vUV);
    FragColor = vec4(texColor.rgb, texColor.a * uAlpha);
}
)";

// =========================================================
// Public Interface
// =========================================================

void VideoPlayer::queue(const std::vector<std::string>& filepaths, bool loop) {
    stop(); // alte Queue aufräumen

    std::lock_guard<std::mutex> lock(m_mutex);
    m_filepaths = filepaths;
    m_loop      = loop;
    m_contexts.assign(filepaths.size(), nullptr);

    m_stopLoader   = false;
    m_loaderThread = std::thread(&VideoPlayer::loaderThreadFunc);
}

void VideoPlayer::queueAdd(const std::string& filepath) {
    std::lock_guard<std::mutex> lock(m_mutex);
    int idx = (int)m_filepaths.size();
    m_filepaths.push_back(filepath);
    m_contexts.push_back(nullptr);

    // Loader-Thread starten falls er nicht läuft
    if (!m_loaderThread.joinable()) {
        m_stopLoader = false;
        m_loaderThread = std::thread([idx]() {
            VideoContext* ctx = loadVideo(m_filepaths[idx]);
            std::lock_guard<std::mutex> lock(m_mutex);
            m_contexts[idx] = ctx;
            m_cv.notify_all();
        });
    } else {
        m_cv.notify_all(); // laufenden Thread wecken
    }
}

void VideoPlayer::play() {
    if (m_state != State::Idle && m_state != State::Finished)
        return;

    initOpenGL();
    m_currentIdx  = 0;
    m_elapsedTime = 0.0;
    m_fadeOutTime = 0.0;
    m_state       = State::Loading;
}

void VideoPlayer::stop() {
    m_stopLoader = true;
    m_cv.notify_all();
    if (m_loaderThread.joinable())
        m_loaderThread.join();

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        for (auto* ctx : m_contexts)
            if (ctx) freeContext(ctx);
        m_contexts.clear();
        m_filepaths.clear();
    }

    m_currentIdx  = -1;
    m_elapsedTime = 0.0;
    m_fadeOutTime = 0.0;
    m_state       = State::Idle;

    destroyOpenGL();
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, 0);
}

void VideoPlayer::setLoop(bool loop) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_loop = loop;
}

void VideoPlayer::update(float deltaTime) {
    if (m_state == State::Idle)
        return;

    // Fade-Out Animation abspielen
    if (m_state == State::Finished) {
        m_fadeOutTime += deltaTime;
        if (m_fadeOutTime >= m_fadeOutDuration) {
            m_state = State::Idle;
        }
        return;
    }

    // Warten bis aktuelles Video geladen ist
    if (m_state == State::Loading) {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_currentIdx >= 0 &&
            m_currentIdx < (int)m_contexts.size() &&
            m_contexts[m_currentIdx] &&
            m_contexts[m_currentIdx]->ready)
        {
            m_frameDuration = 1.0 / m_contexts[m_currentIdx]->fps;
            m_elapsedTime   = 0.0;
            m_state         = State::Playing;
        }
        return;
    }

    // Frame-Timing prüfen
    m_elapsedTime += deltaTime;
    if (m_elapsedTime < m_frameDuration)
        return;

    m_elapsedTime -= m_frameDuration;

    // Kurzer Lock — nur Pointer kopieren
    VideoContext* ctx = nullptr;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_currentIdx >= 0 && m_currentIdx < (int)m_contexts.size()) {
            ctx = m_contexts[m_currentIdx];
        }
    }

    if (!ctx) return;

    // Dekodieren OHNE Lock
    bool hasMore = decodeNextFrame(ctx);
    if (hasMore) {
        uploadFrame(ctx);
    } else {
        // Aktuelles Video fertig → nächstes
        advanceQueue();
    }
}

void VideoPlayer::render() {
    if (m_state == State::Idle) return;

    if (m_state == State::Loading || m_textureID == 0) {
        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        return;
    }

    // State sichern
    GLint prevProgram, prevVAO, prevTexture;
    glGetIntegerv(GL_CURRENT_PROGRAM,      &prevProgram);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &prevVAO);
    GLint prevActiveTexture;
    glGetIntegerv(GL_ACTIVE_TEXTURE,       &prevActiveTexture);
    glActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D,   &prevTexture);

    GLboolean prevDepth  = glIsEnabled(GL_DEPTH_TEST);
    GLboolean prevBlend  = glIsEnabled(GL_BLEND);

    // --- Video rendern ---
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    glUseProgram(m_shaderID);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, m_textureID);
    glUniform1i(glGetUniformLocation(m_shaderID, "uTexture"), 0);

    float alpha = 1.0f;
    if (m_state == State::Finished)
        alpha = 1.0f - (float)(m_fadeOutTime / m_fadeOutDuration);
    glUniform1f(glGetUniformLocation(m_shaderID, "uAlpha"), alpha);

    glBindVertexArray(m_vao);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

    // State wiederherstellen
    glBindVertexArray(prevVAO);
    glUseProgram(prevProgram);
    glBindTexture(GL_TEXTURE_2D, prevTexture);
    glActiveTexture(prevActiveTexture);

    if (prevDepth) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
    if (prevBlend) glEnable(GL_BLEND);      else glDisable(GL_BLEND);
}

bool VideoPlayer::isFinished() {
    return m_state == State::Idle && m_fadeOutTime >= m_fadeOutDuration;
}

void VideoPlayer::setOnFinished(std::function<void()> callback) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_onFinished = std::move(callback);
}

void VideoPlayer::shutdown() {
    m_stopLoader = true;
    m_cv.notify_all();
    if (m_loaderThread.joinable())
        m_loaderThread.join();

    for (auto* ctx : m_contexts)
        if (ctx) freeContext(ctx);

    m_contexts.clear();
    m_filepaths.clear();
    destroyOpenGL();
}

// =========================================================
// Private — OpenGL
// =========================================================

void VideoPlayer::initOpenGL() {
    if (m_vao != 0) return; // bereits initialisiert

    // Fullscreen-Quad: Position (x,y) + UV (u,v)
    float verts[] = {
        -1.0f,  1.0f,  0.0f, 0.0f,  // oben-links
        -1.0f, -1.0f,  0.0f, 1.0f,  // unten-links
         1.0f,  1.0f,  1.0f, 0.0f,  // oben-rechts
         1.0f, -1.0f,  1.0f, 1.0f,  // unten-rechts
    };

    glGenVertexArrays(1, &m_vao);
    glGenBuffers(1, &m_vbo);

    glBindVertexArray(m_vao);
    glBindBuffer(GL_ARRAY_BUFFER, m_vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(verts), verts, GL_STATIC_DRAW);

    // aPos
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);
    // aUV
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)(2 * sizeof(float)));
    glEnableVertexAttribArray(1);

    glBindVertexArray(0);

    // Textur
    glGenTextures(1, &m_textureID);
    glBindTexture(GL_TEXTURE_2D, m_textureID);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);

    // Shader
    m_shaderID = compileShader(VERT_SRC, FRAG_SRC);
}

void VideoPlayer::destroyOpenGL() {
    if (m_vao)       { glDeleteVertexArrays(1, &m_vao);    m_vao       = 0; }
    if (m_vbo)       { glDeleteBuffers(1, &m_vbo);         m_vbo       = 0; }
    if (m_textureID) { glDeleteTextures(1, &m_textureID);  m_textureID = 0; }
    if (m_shaderID)  { glDeleteProgram(m_shaderID);        m_shaderID  = 0; }
}

unsigned int VideoPlayer::compileShader(const char* vert, const char* frag) {
    auto compile = [](GLenum type, const char* src) {
        unsigned int id = glCreateShader(type);
        glShaderSource(id, 1, &src, nullptr);
        glCompileShader(id);
        return id;
    };

    unsigned int vs  = compile(GL_VERTEX_SHADER,   vert);
    unsigned int fs  = compile(GL_FRAGMENT_SHADER, frag);
    unsigned int pid = glCreateProgram();
    glAttachShader(pid, vs);
    glAttachShader(pid, fs);
    glLinkProgram(pid);
    glDeleteShader(vs);
    glDeleteShader(fs);
    return pid;
}

// =========================================================
// Private — FFmpeg
// =========================================================

VideoPlayer::VideoContext* VideoPlayer::loadVideo(const std::string& filepath) {
    auto* ctx = new VideoContext();

    // Datei öffnen
    if (avformat_open_input(&ctx->formatCtx, filepath.c_str(), nullptr, nullptr) < 0) {
        delete ctx;
        return nullptr;
    }

    avformat_find_stream_info(ctx->formatCtx, nullptr);

    // Video- und Audio-Stream finden
    for (unsigned int i = 0; i < ctx->formatCtx->nb_streams; i++) {
        auto* stream = ctx->formatCtx->streams[i];
        if (stream->codecpar->codec_type == AVMEDIA_TYPE_VIDEO && ctx->videoStreamIdx < 0)
            ctx->videoStreamIdx = (int)i;
        if (stream->codecpar->codec_type == AVMEDIA_TYPE_AUDIO && ctx->audioStreamIdx < 0)
            ctx->audioStreamIdx = (int)i;
    }

    if (ctx->videoStreamIdx < 0) {
        avformat_close_input(&ctx->formatCtx);
        delete ctx;
        return nullptr;
    }

    // Video Decoder
    AVCodecParameters* vpar    = ctx->formatCtx->streams[ctx->videoStreamIdx]->codecpar;
    const AVCodec*     vcodec  = avcodec_find_decoder(vpar->codec_id);
    ctx->videoCtx              = avcodec_alloc_context3(vcodec);
    avcodec_parameters_to_context(ctx->videoCtx, vpar);
    avcodec_open2(ctx->videoCtx, vcodec, nullptr);

    ctx->width  = ctx->videoCtx->width;
    ctx->height = ctx->videoCtx->height;

    AVRational fr   = ctx->formatCtx->streams[ctx->videoStreamIdx]->avg_frame_rate;
    ctx->fps        = fr.den > 0 ? (double)fr.num / fr.den : 30.0;
    ctx->duration   = (double)ctx->formatCtx->duration / AV_TIME_BASE;

    // swscale: YUV → RGB
    ctx->swsCtx = sws_getContext(
        ctx->width, ctx->height, ctx->videoCtx->pix_fmt,
        ctx->width, ctx->height, AV_PIX_FMT_RGB24,
        SWS_BILINEAR, nullptr, nullptr, nullptr
    );

    // Frame-Puffer
    ctx->frame    = av_frame_alloc();
    ctx->frameRGB = av_frame_alloc();
    ctx->packet   = av_packet_alloc();

    int bufSize = ctx->width * ctx->height * 3; // RGB24 = 3 Bytes pro Pixel
    uint8_t* buf = (uint8_t*)av_malloc(bufSize);
    ctx->frameRGB->data[0]     = buf;
    ctx->frameRGB->linesize[0] = ctx->width * 3;


    ctx->ready = true;
    return ctx;
}

void VideoPlayer::freeContext(VideoContext* ctx) {
    if (!ctx) return;

    if (ctx->frameRGB && ctx->frameRGB->data[0])
        av_free(ctx->frameRGB->data[0]);

    av_frame_free(&ctx->frame);
    av_frame_free(&ctx->frameRGB);
    av_packet_free(&ctx->packet);

    if (ctx->swsCtx)   sws_freeContext(ctx->swsCtx);
    if (ctx->videoCtx) avcodec_free_context(&ctx->videoCtx);
    if (ctx->audioCtx) avcodec_free_context(&ctx->audioCtx);
    if (ctx->formatCtx) avformat_close_input(&ctx->formatCtx);

    delete ctx;
}

bool VideoPlayer::decodeNextFrame(VideoContext* ctx) {
    while (av_read_frame(ctx->formatCtx, ctx->packet) >= 0) {
        if (ctx->packet->stream_index == ctx->videoStreamIdx) {
            avcodec_send_packet(ctx->videoCtx, ctx->packet);
            av_packet_unref(ctx->packet);

            if (avcodec_receive_frame(ctx->videoCtx, ctx->frame) == 0)
                return true; // Frame erfolgreich dekodiert
        } else {
            av_packet_unref(ctx->packet);
        }
    }
    return false; // Video zu Ende
}

void VideoPlayer::uploadFrame(VideoContext* ctx) {
    // YUV → RGB konvertieren
    sws_scale(ctx->swsCtx,
              ctx->frame->data, ctx->frame->linesize, 0, ctx->height,
              ctx->frameRGB->data, ctx->frameRGB->linesize);

    // In OpenGL Textur hochladen
    glBindTexture(GL_TEXTURE_2D, m_textureID);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB,
                 ctx->width, ctx->height, 0,
                 GL_RGB, GL_UNSIGNED_BYTE, ctx->frameRGB->data[0]);
    glBindTexture(GL_TEXTURE_2D, 0);
}

void VideoPlayer::advanceQueue() {
    std::lock_guard<std::mutex> lock(m_mutex);

    // Aktuellen Kontext freigeben
    if (m_currentIdx >= 0 && m_currentIdx < (int)m_contexts.size()) {
        if (m_contexts[m_currentIdx]) {
            freeContext(m_contexts[m_currentIdx]);
            m_contexts[m_currentIdx] = nullptr;
        }
    }

    m_currentIdx++;

    // Loop — zurück zum Anfang (endlos solange m_loop == true)
    if (m_loop && m_currentIdx >= (int)m_filepaths.size()) {
        m_currentIdx = 0;
        // Kontexte auf nullptr setzen → Loader-Thread lädt sie neu
        m_contexts.assign(m_filepaths.size(), nullptr);
        m_cv.notify_all();
        m_state = State::Loading;
        m_elapsedTime = 0.0;
        return;
    }

    // Queue fertig (loop = false)
    if (m_currentIdx >= (int)m_contexts.size()) {
        m_state = State::Finished;
        m_fadeOutTime = 0.0;
        if (m_onFinished)
            m_onFinished();
        return;
    }

    // Nächstes Video laden
    m_elapsedTime = 0.0;
    m_state = State::Loading;
}

// =========================================================
// Private — Background Loader Thread
// =========================================================

void VideoPlayer::loaderThreadFunc() {
    while (!m_stopLoader) {
        int idxToLoad = -1;
        std::string fileToLoad;

        // Finde das nächste Video das geladen werden muss
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            for (int i = 0; i < (int)m_filepaths.size(); i++) {
                if (!m_contexts[i]) {
                    idxToLoad = i;
                    fileToLoad = m_filepaths[i];
                    break;
                }
            }
        }

        // Nichts zu laden — warten
        if (idxToLoad < 0) {
            std::unique_lock<std::mutex> lock(m_mutex);
            // Einfach 100ms warten ohne Predicate
            m_cv.wait_for(lock, std::chrono::milliseconds(100));
            continue;
        }

        if (m_stopLoader) return;

        // Lade das Video AUSSERHALB des Locks (blocking operation)
        VideoContext* ctx = loadVideo(fileToLoad);

        // Speichere in den Kontext-Array
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (m_stopLoader) {
                if (ctx) freeContext(ctx);
                return;
            }
            if (idxToLoad < (int)m_contexts.size()) {
                m_contexts[idxToLoad] = ctx;
            }
        }

        m_cv.notify_all();
    }
}