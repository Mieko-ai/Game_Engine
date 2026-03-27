#include "../../../include/Resources/video/VideoPlayer.h"
#include <glad/glad.h>
#include <cstring>
#include <stdexcept>
#include <libavutil/imgutils.h>

// =========================================================
// Static Member Definitionen
// =========================================================

// Geteilte GL-Ressourcen
unsigned int VideoPlayer::m_vao           = 0;
unsigned int VideoPlayer::m_vbo           = 0;
unsigned int VideoPlayer::m_shaderID      = 0;
bool         VideoPlayer::m_glInitialized = false;

// Slots
std::vector<VideoPlayer::PlaybackSlot*> VideoPlayer::m_slots;
std::mutex                              VideoPlayer::m_slotsMutex;

// =========================================================
// Shader Quellcode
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
uniform float     uAlpha;
void main() {
    vec4 texColor = texture(uTexture, vUV);
    FragColor = vec4(texColor.rgb, texColor.a * uAlpha);
}
)";

// =========================================================
// Slot-Verwaltung
// =========================================================

VideoPlayer::PlaybackSlot* VideoPlayer::getOrCreateSlot(int slot) {
    std::lock_guard<std::mutex> lock(m_slotsMutex);
    if (slot < 0 || slot >= MAX_SLOTS)
        return nullptr;
    if (slot >= (int)m_slots.size())
        m_slots.resize(slot + 1, nullptr);
    if (!m_slots[slot])
        m_slots[slot] = new PlaybackSlot();
    return m_slots[slot];
}

VideoPlayer::PlaybackSlot* VideoPlayer::getSlot(int slot) {
    std::lock_guard<std::mutex> lock(m_slotsMutex);
    if (slot < 0 || slot >= (int)m_slots.size())
        return nullptr;
    return m_slots[slot];
}

// =========================================================
// Public Interface
// =========================================================

int VideoPlayer::queue(const std::vector<std::string>& filepaths, bool loop, int slot) {
    // slot = -1 → nächsten freien Slot suchen
    if (slot < 0) {
        std::lock_guard<std::mutex> lock(m_slotsMutex);
        slot = (int)m_slots.size(); // append
        if (slot >= MAX_SLOTS) {
            // Wiederverwende ersten Idle-Slot
            slot = 0;
            for (int i = 0; i < (int)m_slots.size(); i++) {
                if (!m_slots[i] || m_slots[i]->state == State::Idle) {
                    slot = i;
                    break;
                }
            }
        }
    }

    // Alten Zustand des Slots aufräumen
    stop(slot);

    PlaybackSlot* s = getOrCreateSlot(slot);
    if (!s) return -1;

    {
        std::lock_guard<std::mutex> lock(s->mutex);
        s->filepaths = filepaths;
        s->loop      = loop;
        s->contexts.assign(filepaths.size(), nullptr);
        s->stopLoader = false;
    }

    s->loaderThread = std::thread(&VideoPlayer::loaderThreadFunc, s);
    return slot;
}

void VideoPlayer::queueAdd(const std::string& filepath, int slot) {
    PlaybackSlot* s = getOrCreateSlot(slot);
    if (!s) return;

    std::lock_guard<std::mutex> lock(s->mutex);
    s->filepaths.push_back(filepath);
    s->contexts.push_back(nullptr);
    s->cv.notify_all();
}

void VideoPlayer::play(int slot) {
    PlaybackSlot* s = getSlot(slot);
    if (!s) return;
    if (s->state != State::Idle && s->state != State::Finished)
        return;

    initSharedGL();
    initSlotTexture(s);

    s->currentIdx   = 0;
    s->elapsedTime  = 0.0;
    s->fadeOutTime  = 0.0;
    s->state        = State::Loading;
}

void VideoPlayer::stop(int slot) {
    PlaybackSlot* s = getSlot(slot);
    if (!s) return;

    s->stopLoader = true;
    s->cv.notify_all();
    if (s->loaderThread.joinable())
        s->loaderThread.join();

    {
        std::lock_guard<std::mutex> lock(s->mutex);
        for (auto* ctx : s->contexts)
            if (ctx) freeContext(ctx);
        s->contexts.clear();
        s->filepaths.clear();
    }

    s->currentIdx  = -1;
    s->elapsedTime = 0.0;
    s->fadeOutTime = 0.0;
    s->state       = State::Idle;

    destroySlotTexture(s);
}

void VideoPlayer::setLoop(bool loop, int slot) {
    PlaybackSlot* s = getSlot(slot);
    if (!s) return;
    std::lock_guard<std::mutex> lock(s->mutex);
    s->loop = loop;
}

void VideoPlayer::update(float deltaTime, int slot) {
    PlaybackSlot* s = getSlot(slot);
    if (!s || s->state == State::Idle) return;

    // Fade-Out laufen lassen
    if (s->state == State::Finished) {
        s->fadeOutTime += deltaTime;
        if (s->fadeOutTime >= FADE_OUT_DURATION)
            s->state = State::Idle;
        return;
    }

    // Warten bis Video geladen ist
    if (s->state == State::Loading) {
        std::lock_guard<std::mutex> lock(s->mutex);
        if (s->currentIdx >= 0 &&
            s->currentIdx < (int)s->contexts.size() &&
            s->contexts[s->currentIdx] &&
            s->contexts[s->currentIdx]->ready)
        {
            s->frameDuration = 1.0 / s->contexts[s->currentIdx]->fps;
            s->elapsedTime   = 0.0;
            s->state         = State::Playing;
        }
        return;
    }

    // Frame-Timing
    s->elapsedTime += deltaTime;
    if (s->elapsedTime < s->frameDuration) return;
    s->elapsedTime -= s->frameDuration;

    VideoContext* ctx = nullptr;
    {
        std::lock_guard<std::mutex> lock(s->mutex);
        if (s->currentIdx >= 0 && s->currentIdx < (int)s->contexts.size())
            ctx = s->contexts[s->currentIdx];
    }
    if (!ctx) return;

    if (decodeNextFrame(ctx))
        uploadFrame(ctx, s->textureID);
    else
        advanceQueue(s);
}

void VideoPlayer::render(int slot) {
    PlaybackSlot* s = getSlot(slot);
    if (!s || s->state == State::Idle) return;

    if (s->state == State::Loading || s->textureID == 0) {
        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        return;
    }

    // GL-State sichern
    GLint prevProgram, prevVAO, prevTexture, prevActiveTexture;
    glGetIntegerv(GL_CURRENT_PROGRAM,      &prevProgram);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &prevVAO);
    glGetIntegerv(GL_ACTIVE_TEXTURE,       &prevActiveTexture);
    glActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D,   &prevTexture);

    GLboolean prevDepth = glIsEnabled(GL_DEPTH_TEST);
    GLboolean prevBlend = glIsEnabled(GL_BLEND);

    // Rendern
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    glUseProgram(m_shaderID);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, s->textureID);
    glUniform1i(glGetUniformLocation(m_shaderID, "uTexture"), 0);

    float alpha = 1.0f;
    if (s->state == State::Finished)
        alpha = 1.0f - (float)(s->fadeOutTime / FADE_OUT_DURATION);
    glUniform1f(glGetUniformLocation(m_shaderID, "uAlpha"), alpha);

    glBindVertexArray(m_vao);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

    // GL-State wiederherstellen
    glBindVertexArray(prevVAO);
    glUseProgram(prevProgram);
    glBindTexture(GL_TEXTURE_2D, prevTexture);
    glActiveTexture(prevActiveTexture);
    if (prevDepth) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
    if (prevBlend) glEnable(GL_BLEND);      else glDisable(GL_BLEND);
}

bool VideoPlayer::isFinished(int slot) {
    PlaybackSlot* s = getSlot(slot);
    if (!s) return true;
    return s->state == State::Idle && s->fadeOutTime >= FADE_OUT_DURATION;
}

void VideoPlayer::setOnFinished(std::function<void()> callback, int slot) {
    PlaybackSlot* s = getOrCreateSlot(slot);
    if (!s) return;
    std::lock_guard<std::mutex> lock(s->mutex);
    s->onFinished = std::move(callback);
}

void VideoPlayer::shutdown() {
    // Alle Slots stoppen
    {
        std::lock_guard<std::mutex> lock(m_slotsMutex);
        for (auto* s : m_slots) {
            if (!s) continue;
            s->stopLoader = true;
            s->cv.notify_all();
        }
    }
    {
        std::lock_guard<std::mutex> lock(m_slotsMutex);
        for (auto* s : m_slots) {
            if (!s) continue;
            if (s->loaderThread.joinable())
                s->loaderThread.join();
            for (auto* ctx : s->contexts)
                if (ctx) freeContext(ctx);
            destroySlotTexture(s);
            delete s;
        }
        m_slots.clear();
    }
    destroySharedGL();
}

// =========================================================
// Private — OpenGL (Shared)
// =========================================================

void VideoPlayer::initSharedGL() {
    if (m_glInitialized) return;

    float verts[] = {
        -1.0f,  1.0f,  0.0f, 0.0f,
        -1.0f, -1.0f,  0.0f, 1.0f,
         1.0f,  1.0f,  1.0f, 0.0f,
         1.0f, -1.0f,  1.0f, 1.0f,
    };

    glGenVertexArrays(1, &m_vao);
    glGenBuffers(1, &m_vbo);
    glBindVertexArray(m_vao);
    glBindBuffer(GL_ARRAY_BUFFER, m_vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(verts), verts, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)(2 * sizeof(float)));
    glEnableVertexAttribArray(1);
    glBindVertexArray(0);

    m_shaderID     = compileShader(VERT_SRC, FRAG_SRC);
    m_glInitialized = true;
}

void VideoPlayer::destroySharedGL() {
    if (m_vao)      { glDeleteVertexArrays(1, &m_vao); m_vao = 0; }
    if (m_vbo)      { glDeleteBuffers(1, &m_vbo);      m_vbo = 0; }
    if (m_shaderID) { glDeleteProgram(m_shaderID);     m_shaderID = 0; }
    m_glInitialized = false;
}

void VideoPlayer::initSlotTexture(PlaybackSlot* s) {
    if (s->textureID != 0) return;
    glGenTextures(1, &s->textureID);
    glBindTexture(GL_TEXTURE_2D, s->textureID);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);
}

void VideoPlayer::destroySlotTexture(PlaybackSlot* s) {
    if (s->textureID) {
        glDeleteTextures(1, &s->textureID);
        s->textureID = 0;
    }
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
    glAttachShader(pid, vs); glAttachShader(pid, fs);
    glLinkProgram(pid);
    glDeleteShader(vs); glDeleteShader(fs);
    return pid;
}

// =========================================================
// Private — FFmpeg
// =========================================================

VideoPlayer::VideoContext* VideoPlayer::loadVideo(const std::string& filepath) {
    auto* ctx = new VideoContext();

    if (avformat_open_input(&ctx->formatCtx, filepath.c_str(), nullptr, nullptr) < 0) {
        delete ctx; return nullptr;
    }
    avformat_find_stream_info(ctx->formatCtx, nullptr);

    for (unsigned int i = 0; i < ctx->formatCtx->nb_streams; i++) {
        auto* stream = ctx->formatCtx->streams[i];
        if (stream->codecpar->codec_type == AVMEDIA_TYPE_VIDEO && ctx->videoStreamIdx < 0)
            ctx->videoStreamIdx = (int)i;
        if (stream->codecpar->codec_type == AVMEDIA_TYPE_AUDIO && ctx->audioStreamIdx < 0)
            ctx->audioStreamIdx = (int)i;
    }

    if (ctx->videoStreamIdx < 0) {
        avformat_close_input(&ctx->formatCtx); delete ctx; return nullptr;
    }

    AVCodecParameters* vpar   = ctx->formatCtx->streams[ctx->videoStreamIdx]->codecpar;
    const AVCodec*     vcodec = avcodec_find_decoder(vpar->codec_id);
    ctx->videoCtx             = avcodec_alloc_context3(vcodec);
    avcodec_parameters_to_context(ctx->videoCtx, vpar);
    avcodec_open2(ctx->videoCtx, vcodec, nullptr);

    ctx->width  = ctx->videoCtx->width;
    ctx->height = ctx->videoCtx->height;

    AVRational fr = ctx->formatCtx->streams[ctx->videoStreamIdx]->avg_frame_rate;
    ctx->fps      = fr.den > 0 ? (double)fr.num / fr.den : 30.0;
    ctx->duration = (double)ctx->formatCtx->duration / AV_TIME_BASE;

    ctx->swsCtx = sws_getContext(
        ctx->width, ctx->height, ctx->videoCtx->pix_fmt,
        ctx->width, ctx->height, AV_PIX_FMT_RGB24,
        SWS_BILINEAR, nullptr, nullptr, nullptr
    );

    ctx->frame    = av_frame_alloc();
    ctx->frameRGB = av_frame_alloc();
    ctx->packet   = av_packet_alloc();

    uint8_t* buf = (uint8_t*)av_malloc(ctx->width * ctx->height * 3);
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
    if (ctx->swsCtx)    sws_freeContext(ctx->swsCtx);
    if (ctx->videoCtx)  avcodec_free_context(&ctx->videoCtx);
    if (ctx->audioCtx)  avcodec_free_context(&ctx->audioCtx);
    if (ctx->formatCtx) avformat_close_input(&ctx->formatCtx);
    delete ctx;
}

bool VideoPlayer::decodeNextFrame(VideoContext* ctx) {
    while (av_read_frame(ctx->formatCtx, ctx->packet) >= 0) {
        if (ctx->packet->stream_index == ctx->videoStreamIdx) {
            avcodec_send_packet(ctx->videoCtx, ctx->packet);
            av_packet_unref(ctx->packet);
            if (avcodec_receive_frame(ctx->videoCtx, ctx->frame) == 0)
                return true;
        } else {
            av_packet_unref(ctx->packet);
        }
    }
    return false;
}

void VideoPlayer::uploadFrame(VideoContext* ctx, unsigned int textureID) {
    sws_scale(ctx->swsCtx,
              ctx->frame->data, ctx->frame->linesize, 0, ctx->height,
              ctx->frameRGB->data, ctx->frameRGB->linesize);

    glBindTexture(GL_TEXTURE_2D, textureID);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB,
                 ctx->width, ctx->height, 0,
                 GL_RGB, GL_UNSIGNED_BYTE, ctx->frameRGB->data[0]);
    glBindTexture(GL_TEXTURE_2D, 0);
}

// =========================================================
// Private — Queue-Logik
// =========================================================

void VideoPlayer::advanceQueue(PlaybackSlot* s) {
    std::lock_guard<std::mutex> lock(s->mutex);

    if (s->currentIdx >= 0 && s->currentIdx < (int)s->contexts.size()) {
        freeContext(s->contexts[s->currentIdx]);
        s->contexts[s->currentIdx] = nullptr;
    }

    s->currentIdx++;

    if (s->loop && s->currentIdx >= (int)s->filepaths.size()) {
        s->currentIdx = 0;
        s->contexts.assign(s->filepaths.size(), nullptr);
        s->cv.notify_all();
        s->state       = State::Loading;
        s->elapsedTime = 0.0;
        return;
    }

    if (s->currentIdx >= (int)s->contexts.size()) {
        s->state       = State::Finished;
        s->fadeOutTime = 0.0;
        if (s->onFinished) s->onFinished();
        return;
    }

    s->elapsedTime = 0.0;
    s->state       = State::Loading;
}

// =========================================================
// Private — Loader Thread
// =========================================================

void VideoPlayer::loaderThreadFunc(PlaybackSlot* s) {
    while (!s->stopLoader) {
        int         idxToLoad  = -1;
        std::string fileToLoad;

        {
            std::lock_guard<std::mutex> lock(s->mutex);
            for (int i = 0; i < (int)s->filepaths.size(); i++) {
                if (!s->contexts[i]) {
                    idxToLoad  = i;
                    fileToLoad = s->filepaths[i];
                    break;
                }
            }
        }

        if (idxToLoad < 0) {
            std::unique_lock<std::mutex> lock(s->mutex);
            s->cv.wait_for(lock, std::chrono::milliseconds(100));
            continue;
        }

        if (s->stopLoader) return;

        VideoContext* ctx = loadVideo(fileToLoad);

        {
            std::lock_guard<std::mutex> lock(s->mutex);
            if (s->stopLoader) {
                if (ctx) freeContext(ctx);
                return;
            }
            if (idxToLoad < (int)s->contexts.size())
                s->contexts[idxToLoad] = ctx;
        }

        s->cv.notify_all();
    }
}