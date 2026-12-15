#include "TextureManager.h"

#include "stb_image.h"

#include <iostream>
#include <cassert>
#include <cstring>
#include <algorithm>

// -------- static storage (Definitionen) -------
bool TextureManager::s_initialized = false;
int  TextureManager::s_nextTextureID = 0;

int  TextureManager::s_maxTextureSize   = 0;
int  TextureManager::s_maxArrayLayers   = 0;

std::vector<TextureArrayGPU> TextureManager::s_arrays;
std::vector<TextureEntry>    TextureManager::s_entries;

std::unordered_map<TextureRequestKey, int, TextureRequestKeyHash> TextureManager::s_requestCache;

std::vector<TextureRuntimeInfo> TextureManager::s_runtimeInfo;
ThreadSafeQueue<TextureUploadJob> TextureManager::s_pendingUploads;
std::unordered_map<TextureRequestKey, TextureHandle, TextureRequestKeyHash> TextureManager::s_pendingHandles;
std::unordered_map<TextureRequestKey, TextureHandle, TextureRequestKeyHash> TextureManager::s_finalHandles;

std::mutex TextureManager::s_mutex;



// -------------------------------------------------
// init()
// -------------------------------------------------
void TextureManager::init() {
    if (s_initialized) return;


    glGetIntegerv(GL_MAX_TEXTURE_SIZE,        &s_maxTextureSize);
    glGetIntegerv(GL_MAX_ARRAY_TEXTURE_LAYERS,&s_maxArrayLayers);

    s_initialized = true;
    s_nextTextureID = 0;

    s_arrays.clear();
    s_entries.clear();
    s_requestCache.clear();
    s_runtimeInfo.clear();
    s_pendingHandles.clear();
    // s_pendingUploads ist unsere Queue, muss nicht gecleart werden hier
}


// -------------------------------------------------
// enqueueLoadRequest (Loader-Thread)
// -------------------------------------------------
TextureHandle TextureManager::enqueueLoadRequest(const std::string& path,
                                                 int frameWidth,
                                                 int frameHeight,
                                                 int frameCount,
                                                 int meshID,
                                                 bool flipVertically,
                                                 bool srgb,
                                                 GLint minFilter,
                                                 GLint magFilter,
                                                 GLint wrapS,
                                                 GLint wrapT)
{
    assert(s_initialized);

    TextureRequestKey requestKey{
        path,
        frameWidth,
        frameHeight,
        frameCount,
        flipVertically,
        srgb,
        minFilter,
        magFilter,
        wrapS,
        wrapT
    };

    TextureHandle handleToReturn = -1;

    {
        std::scoped_lock<std::mutex> lock(s_mutex);

        if (auto itFinal = s_finalHandles.find(requestKey); itFinal != s_finalHandles.end()) {
            handleToReturn = itFinal->second;
            if (meshID >= 0 && handleToReturn >= 0 && handleToReturn < (int)s_runtimeInfo.size()) {
                s_runtimeInfo[handleToReturn].meshID = meshID;
            }
            return handleToReturn;
        }

        if (auto existingTexID = findExistingTextureID(requestKey)) {
            TextureHandle newHandle = static_cast<TextureHandle>(s_runtimeInfo.size());

            TextureRuntimeInfo runtimeInfo;
            runtimeInfo.textureID  = *existingTexID;
            runtimeInfo.baseLayer  = getBaseLayerUnlocked(*existingTexID);
            runtimeInfo.frameCount = getFrameCountUnlocked(*existingTexID);
            runtimeInfo.meshID     = meshID;

            s_runtimeInfo.push_back(runtimeInfo);
            s_finalHandles[requestKey] = newHandle;

            if (meshID >= 0) {
                setMeshForTextureUnlocked(*existingTexID, meshID);
            }

            return newHandle;
        }

        if (auto itPending = s_pendingHandles.find(requestKey); itPending != s_pendingHandles.end()) {
            handleToReturn = itPending->second;
            if (meshID >= 0 && handleToReturn >= 0 && handleToReturn < (int)s_runtimeInfo.size()) {
                s_runtimeInfo[handleToReturn].meshID = meshID;
            }
            return handleToReturn;
        }
    }

    {
        std::scoped_lock<std::mutex> lock(s_mutex);
        handleToReturn = static_cast<TextureHandle>(s_runtimeInfo.size());

        TextureRuntimeInfo runtimeInfo;
        runtimeInfo.textureID  = -1;
        runtimeInfo.baseLayer  = -1;
        runtimeInfo.frameCount = frameCount;
        runtimeInfo.meshID     = meshID;

        s_runtimeInfo.push_back(runtimeInfo);
        s_pendingHandles[requestKey] = handleToReturn;
    }

    int sheetPixelWidth  = 0;
    int sheetPixelHeight = 0;
    std::vector<unsigned char> decodedPixelsRGBA =
        loadImageRGBA8(path, sheetPixelWidth, sheetPixelHeight, flipVertically);

    if (decodedPixelsRGBA.empty()) {
        std::scoped_lock<std::mutex> lock(s_mutex);
        if (handleToReturn >= 0 && handleToReturn < (int)s_runtimeInfo.size()) {
            auto &info = s_runtimeInfo[handleToReturn];
            info.textureID  = -1;
            info.baseLayer  = -1;
            info.frameCount = 0;
            info.meshID     = -1;
        }
        s_pendingHandles.erase(requestKey);
        return handleToReturn;
    }

    TextureUploadJob uploadJob;
    uploadJob.handle            = handleToReturn;
    uploadJob.sourcePath        = path;
    uploadJob.frameWidth        = frameWidth;
    uploadJob.frameHeight       = frameHeight;
    uploadJob.frameCount        = frameCount;
    uploadJob.fullSheetPixels   = std::move(decodedPixelsRGBA);
    uploadJob.sheetWidth        = sheetPixelWidth;
    uploadJob.sheetHeight       = sheetPixelHeight;
    uploadJob.meshID            = meshID;
    uploadJob.flipVertically    = flipVertically;
    uploadJob.srgb              = srgb;
    uploadJob.minFilter         = minFilter;
    uploadJob.magFilter         = magFilter;
    uploadJob.wrapS             = wrapS;
    uploadJob.wrapT             = wrapT;

    s_pendingUploads.push(std::move(uploadJob));

    return handleToReturn;
}

TextureHandle TextureManager::enqueueImageLoadRequest(const std::string& path,
                                                       bool flipVertically,
                                                       bool srgb,
                                                       GLint minFilter,
                                                       GLint magFilter,
                                                       GLint wrapS,
                                                       GLint wrapT) {
    int width = 0;
    int height = 0;
    int components = 0;
    if (!stbi_info(path.c_str(), &width, &height, &components) || width <= 0 || height <= 0) {
        std::cerr << "[TextureManager] Bildheader nicht lesbar: " << path << '\n';
        return -1;
    }
    return enqueueLoadRequest(path, width, height, 1, -1, flipVertically, srgb,
                              minFilter, magFilter, wrapS, wrapT);
}

// -------------------------------------------------
// loadImageRGBA8
// -------------------------------------------------
std::vector<unsigned char> TextureManager::loadImageRGBA8(
        const std::string& path,
        int& outWidth,
        int& outHeight,
        bool flipVertically)
{
    int comp = 0;
    unsigned char* data = stbi_load(path.c_str(), &outWidth, &outHeight, &comp, STBI_rgb_alpha);
    if (!data) {
        std::cerr << "[TextureManager] Bild laden fehlgeschlagen: " << path << "\n";
        outWidth = 0;
        outHeight = 0;
        return {};
    }

    size_t pixelBytes = (size_t)outWidth * (size_t)outHeight * 4;
    std::vector<unsigned char> pixels(pixelBytes);
    const size_t rowBytes = static_cast<size_t>(outWidth) * 4;
    if (!flipVertically) {
        std::memcpy(pixels.data(), data, pixelBytes);
    } else {
        for (int y = 0; y < outHeight; ++y) {
            const size_t sourceRow = static_cast<size_t>(outHeight - 1 - y) * rowBytes;
            const size_t targetRow = static_cast<size_t>(y) * rowBytes;
            std::memcpy(pixels.data() + targetRow, data + sourceRow, rowBytes);
        }
    }

    stbi_image_free(data);
    return pixels;
}


// -------------------------------------------------
// findExistingTextureID
// -------------------------------------------------
std::optional<int> TextureManager::findExistingTextureID(const TextureRequestKey& key) {
    auto it = s_requestCache.find(key);
    if (it != s_requestCache.end()) {
        return it->second;
    }
    return std::nullopt;
}


// -------------------------------------------------
// findOrCreateArray
// -------------------------------------------------
int TextureManager::findOrCreateArray(int frameWidth,
                                      int frameHeight,
                                      int framesNeeded,
                                      bool srgb,
                                      GLint minFilter,
                                      GLint magFilter,
                                      GLint wrapS,
                                      GLint wrapT)
{
    assert(s_initialized && "TextureManager::init() muss vorher laufen");

    if (frameWidth  > s_maxTextureSize ||
        frameHeight > s_maxTextureSize) {
        std::cerr << "[TextureManager] Frame (" << frameWidth << "x" << frameHeight
                  << ") über GPU Limit (" << s_maxTextureSize << ")\n";
        return -1;
    }
    if (frameWidth <= 0 || frameHeight <= 0 || framesNeeded <= 0) {
        std::cerr << "[TextureManager] Ungültige Array-Abmessungen oder Layerzahl.\n";
        return -1;
    }
    if (framesNeeded > s_maxArrayLayers) {
        std::cerr << "[TextureManager] Zu viele Frames für ein einzelnes Array: "
                  << framesNeeded << " > " << s_maxArrayLayers << "\n";
        return -1;
    }

    for (int i = 0; i < (int)s_arrays.size(); i++) {
        TextureArrayGPU &arr = s_arrays[i];
        if (arr.pixelWidth  == frameWidth &&
            arr.pixelHeight == frameHeight &&
            arr.srgb == srgb &&
            arr.minFilter == minFilter &&
            arr.magFilter == magFilter &&
            arr.wrapS == wrapS &&
            arr.wrapT == wrapT) {

            int freieLayer = arr.maxLayers - arr.usedLayers;
            if (freieLayer >= framesNeeded) {
                return i;
            }
        }
    }

    TextureArrayGPU newArr{};
    glGenTextures(1, &newArr.glHandle);
    glBindTexture(GL_TEXTURE_2D_ARRAY, newArr.glHandle);

    newArr.pixelWidth  = frameWidth;
    newArr.pixelHeight = frameHeight;
    newArr.srgb = srgb;
    newArr.minFilter = minFilter;
    newArr.magFilter = magFilter;
    newArr.wrapS = wrapS;
    newArr.wrapT = wrapT;

    // Keep spare array capacity bounded by memory, not only by frame dimensions.
    // The previous 1 MiB threshold reserved 256 layers for a 512x512 image
    // (256 MiB), even when the request contained a single frame.
    size_t bytesPerFrame = (size_t)frameWidth * frameHeight * 4;
    constexpr size_t kTargetArrayReservationBytes = 16u * 1024u * 1024u;
    const size_t budgetLayers = std::max<size_t>(1, kTargetArrayReservationBytes / bytesPerFrame);
    const int maxReserve = static_cast<int>(std::min<size_t>(
        static_cast<size_t>(s_maxArrayLayers), budgetLayers));
    int reserveLayers = std::max(maxReserve, framesNeeded);

    newArr.maxLayers  = reserveLayers;
    newArr.usedLayers = 0;

    glTexImage3D(
        GL_TEXTURE_2D_ARRAY,
        0,
        srgb ? GL_SRGB8_ALPHA8 : GL_RGBA8,
        frameWidth,
        frameHeight,
        reserveLayers,
        0,
        GL_RGBA,
        GL_UNSIGNED_BYTE,
        nullptr
    );

    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, wrapS);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, wrapT);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, minFilter);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, magFilter);

    s_arrays.push_back(newArr);
    return (int)s_arrays.size() - 1;
}


// -------------------------------------------------
// isTextureReady / getters via Handle
// -------------------------------------------------
std::optional<TextureRuntimeInfo> TextureManager::getRuntimeInfo(TextureHandle handle) {
    std::lock_guard<std::mutex> lock(s_mutex);
    if (handle < 0 || handle >= (int)s_runtimeInfo.size()) return std::nullopt;
    return s_runtimeInfo[handle];
}

bool TextureManager::isTextureReady(TextureHandle handle) {
    auto info = getRuntimeInfo(handle);
    return info.has_value() && info->textureID >= 0;
}

int TextureManager::getTextureIDFromHandle(TextureHandle handle) {
    auto info = getRuntimeInfo(handle);
    if (!info.has_value() || info->textureID < 0) return -1;
    return info->textureID;
}

int TextureManager::getBaseLayerFromHandle(TextureHandle handle) {
    auto info = getRuntimeInfo(handle);
    if (!info.has_value() || info->textureID < 0) return -1;
    return info->baseLayer;
}

int TextureManager::getFrameCountFromHandle(TextureHandle handle) {
    auto info = getRuntimeInfo(handle);
    if (!info.has_value() || info->textureID < 0) return 0;
    return info->frameCount;
}

void TextureManager::bindFromHandle(TextureHandle handle, GLuint textureUnit) {
    auto info = getRuntimeInfo(handle);
    if (!info.has_value() || info->textureID < 0) return;

    bindTextureArray(info->textureID, textureUnit);
}


// -------------------------------------------------
// uploadFramesToArray
// -------------------------------------------------
void TextureManager::uploadFramesToArray(TextureArrayGPU& array,
                                         const unsigned char* fullSheetPixels,
                                         int sheetWidth,
                                         int sheetHeight,
                                         int frameWidth,
                                         int frameHeight,
                                         int frameCount,
                                         int dstStartLayer)
{
    glBindTexture(GL_TEXTURE_2D_ARRAY, array.glHandle);

    const int bytesPerPixel = 4;
    const int sheetStride   = sheetWidth * bytesPerPixel;

    const int framesPerRow = sheetWidth / frameWidth;
    const int framesPerCol = sheetHeight / frameHeight;

    for (int i = 0; i < frameCount; i++) {
        int col = i % framesPerRow;
        int row = i / framesPerRow;
        int flippedRow = (framesPerCol - 1) - row; // stbi_set_flip_vertically_on_load kompensieren
        int frameX = col * frameWidth;
        int frameY = flippedRow * frameHeight;

        if (frameX + frameWidth > sheetWidth ||
            frameY + frameHeight > sheetHeight) {
            std::cerr << "[TextureManager] WARN Frame " << i
                      << " liegt teilweise außerhalb vom Sheet.\n";
            continue;
        }

        std::vector<unsigned char> oneFramePixels;
        oneFramePixels.resize((size_t)frameWidth * (size_t)frameHeight * bytesPerPixel);

        for (int row = 0; row < frameHeight; row++) {
            const unsigned char* srcRow = fullSheetPixels
                                        + ((frameY + row) * sheetStride)
                                        + ( frameX * bytesPerPixel );

            unsigned char* dstRow = oneFramePixels.data()
                                        + ( row * frameWidth * bytesPerPixel );

            std::memcpy(dstRow, srcRow, (size_t)frameWidth * bytesPerPixel);
        }

        glTexSubImage3D(
            GL_TEXTURE_2D_ARRAY,
            0,
            0,
            0,
            dstStartLayer + i,
            frameWidth,
            frameHeight,
            1,
            GL_RGBA,
            GL_UNSIGNED_BYTE,
            oneFramePixels.data()
        );
    }

    glGenerateMipmap(GL_TEXTURE_2D_ARRAY);
}


// -------------------------------------------------
// registerTexture (Sync Pfad)
// -------------------------------------------------
TextureHandle TextureManager::registerTexture(const std::string& path,
                                    int frameWidth,
                                    int frameHeight,
                                    int frameCount)
{
    assert(s_initialized && "TextureManager::init() wurde nicht aufgerufen");

    TextureRequestKey reqKey{path, frameWidth, frameHeight, frameCount, true, false,
                             GL_NEAREST, GL_NEAREST, GL_CLAMP_TO_EDGE, GL_CLAMP_TO_EDGE};
    {
        std::scoped_lock<std::mutex> lock(s_mutex);
        if (auto existing = findExistingTextureID(reqKey)) {
            return *existing;
        }
    }

    int sheetW = 0;
    int sheetH = 0;
    std::vector<unsigned char> pixels = loadImageRGBA8(path, sheetW, sheetH, true);
    if (pixels.empty()) {
        return -1;
    }

    // Resize single-frame image to the requested frame dimensions if sizes differ
    if (frameCount == 1 && (sheetW != frameWidth || sheetH != frameHeight)) {
        std::cout << "[TM] Resize " << path << " "
                  << sheetW << "x" << sheetH << " -> "
                  << frameWidth << "x" << frameHeight << "\n";
        std::vector<unsigned char> scaled(frameWidth * frameHeight * 4);
        for (int y = 0; y < frameHeight; y++) {
            for (int x = 0; x < frameWidth; x++) {
                int sx = x * sheetW / frameWidth;
                int sy = y * sheetH / frameHeight;
                int si = (sy * sheetW + sx) * 4;
                int di = (y * frameWidth + x) * 4;
                scaled[di+0] = pixels[si+0];
                scaled[di+1] = pixels[si+1];
                scaled[di+2] = pixels[si+2];
                scaled[di+3] = pixels[si+3];
            }
        }
        pixels = std::move(scaled);
        sheetW = frameWidth;
        sheetH = frameHeight;
    }

    if (sheetW < frameWidth * frameCount || sheetH < frameHeight) {
        std::cerr << "[TextureManager] WARN: Sheet-Auflösung kleiner als erwartet. "
                  << "Sheet(" << sheetW << "x" << sheetH << ") "
                  << "Frames(" << frameWidth << "x" << frameHeight
                  << " * " << frameCount << ") ";
    }

    std::unique_lock<std::mutex> lock(s_mutex);
    if (auto existing = findExistingTextureID(reqKey)) {
        return *existing;
    }

    int arrayIdx = findOrCreateArray(frameWidth, frameHeight, frameCount, false,
                                     GL_NEAREST, GL_NEAREST,
                                     GL_CLAMP_TO_EDGE, GL_CLAMP_TO_EDGE);
    if (arrayIdx < 0) {
        std::cerr << "[TextureManager] Konnte kein TextureArray bekommen";
        return -1;
    }

    TextureArrayGPU& arr = s_arrays[arrayIdx];
    int baseLayer = arr.usedLayers;

    uploadFramesToArray(
        arr,
        pixels.data(),
        sheetW,
        sheetH,
        frameWidth,
        frameHeight,
        frameCount,
        baseLayer
    );

    arr.usedLayers += frameCount;

    TextureEntry entry;
    entry.managerTextureID = s_nextTextureID;
    entry.arrayIndex       = arrayIdx;
    entry.baseLayer        = baseLayer;
    entry.frameCount       = frameCount;
    entry.frameWidth       = frameWidth;
    entry.frameHeight      = frameHeight;
    entry.sourcePath       = path;
    entry.meshID           = -1;

    s_entries.push_back(entry);

    int outID = s_nextTextureID;
    s_nextTextureID++;

    s_requestCache[reqKey] = outID;

    return outID;
}


// -------------------------------------------------
// finalizeTextureOnGPU (RENDER THREAD ONLY)
// -------------------------------------------------
int TextureManager::finalizeTextureOnGPU(const std::string& path,
                                         int frameWidth,
                                         int frameHeight,
                                         int frameCount,
                                         const std::vector<unsigned char>& fullSheetPixels,
                                         int sheetWidth,
                                         int sheetHeight,
                                         int meshID,
                                         bool flipVertically,
                                         bool srgb,
                                         GLint minFilter,
                                         GLint magFilter,
                                         GLint wrapS,
                                         GLint wrapT)
{
    TextureRequestKey reqKey{path, frameWidth, frameHeight, frameCount,
                             flipVertically, srgb, minFilter, magFilter, wrapS, wrapT};
    if (auto existing = findExistingTextureID(reqKey)) {
        if (meshID >= 0) {
            setMeshForTextureUnlocked(*existing, meshID);
        }
        return *existing;
    }

    int arrayIdx = findOrCreateArray(frameWidth, frameHeight, frameCount, srgb,
                                     minFilter, magFilter, wrapS, wrapT);
    if (arrayIdx < 0) {
        std::cerr << "[TextureManager] finalizeTextureOnGPU: kein gültiges Array\n";
        return -1;
    }

    TextureArrayGPU& arr = s_arrays[arrayIdx];
    int baseLayer = arr.usedLayers;

    uploadFramesToArray(
        arr,
        fullSheetPixels.data(),
        sheetWidth,
        sheetHeight,
        frameWidth,
        frameHeight,
        frameCount,
        baseLayer
    );

    arr.usedLayers += frameCount;

    TextureEntry entry;
    entry.managerTextureID = s_nextTextureID;
    entry.arrayIndex       = arrayIdx;
    entry.baseLayer        = baseLayer;
    entry.frameCount       = frameCount;
    entry.frameWidth       = frameWidth;
    entry.frameHeight      = frameHeight;
    entry.sourcePath       = path;
    entry.meshID           = meshID;

    s_entries.push_back(entry);

    int outID = s_nextTextureID;
    s_nextTextureID++;

    s_requestCache[reqKey] = outID;

    return outID;
}


// -------------------------------------------------
// processPendingUploads (RENDER THREAD)
// -------------------------------------------------
std::vector<int> TextureManager::processPendingUploads() {
    std::vector<int> createdTextureIDs;
    static thread_local std::vector<TextureUploadJob> jobs;

    s_pendingUploads.drain_into(jobs);
    createdTextureIDs.reserve(jobs.size());

    for (TextureUploadJob& job : jobs) {
        std::unique_lock<std::mutex> lock(s_mutex);
        int texID = finalizeTextureOnGPU(
            job.sourcePath,
            job.frameWidth,
            job.frameHeight,
            job.frameCount,
            job.fullSheetPixels,
            job.sheetWidth,
            job.sheetHeight,
            job.meshID,
            job.flipVertically,
            job.srgb,
            job.minFilter,
            job.magFilter,
            job.wrapS,
            job.wrapT
        );

        if (texID >= 0) {
            createdTextureIDs.push_back(texID);

            TextureRuntimeInfo &info = s_runtimeInfo[job.handle];
            info.textureID  = texID;
            info.baseLayer  = getBaseLayerUnlocked(texID);
            info.frameCount = getFrameCountUnlocked(texID);
            info.meshID     = job.meshID;

            TextureRequestKey finishedKey{
                job.sourcePath,
                job.frameWidth,
                job.frameHeight,
                job.frameCount,
                job.flipVertically,
                job.srgb,
                job.minFilter,
                job.magFilter,
                job.wrapS,
                job.wrapT
            };

            s_finalHandles[finishedKey] = job.handle;

            auto it = s_pendingHandles.find(finishedKey);
            if (it != s_pendingHandles.end() && it->second == job.handle) {
                s_pendingHandles.erase(it);
            }
        }
        lock.unlock();
    }

    jobs.clear();

    return createdTextureIDs;
}


// -------------------------------------------------
// Mesh-Verknüpfung
// -------------------------------------------------
void TextureManager::setMeshForTexture(int textureID, int meshID) {
    std::lock_guard<std::mutex> lock(s_mutex);
    setMeshForTextureUnlocked(textureID, meshID);
}

void TextureManager::setMeshForTextureUnlocked(int textureID, int meshID) {
    for (auto &t : s_entries) {
        if (t.managerTextureID == textureID) {
            if (t.meshID == meshID) {
                return;
            }
            if (t.meshID != -1 && t.meshID != meshID) {
                std::cerr << "[TextureManager] WARN: TextureID "
                          << textureID << " war schon Mesh "
                          << t.meshID << " zugeordnet, jetzt "
                          << meshID << "\n";
            }

            t.meshID = meshID;
            return;
        }
    }

    std::cerr << "[TextureManager] WARN: setMeshForTexture: TextureID "
              << textureID << " nicht gefunden!\n";
}

int TextureManager::getMeshForTexture(int textureID) {
    std::lock_guard<std::mutex> lock(s_mutex);
    return getMeshForTextureUnlocked(textureID);
}

int TextureManager::getMeshForTextureUnlocked(int textureID) {
    for (auto &t : s_entries) {
        if (t.managerTextureID == textureID) {
            return t.meshID;
        }
    }
    return -1;
}


// -------------------------------------------------
// bindTextureArray
// -------------------------------------------------
void TextureManager::bindTextureArray(int textureID, GLuint textureUnit) {
    std::lock_guard<std::mutex> lock(s_mutex);
    bindTextureArrayUnlocked(textureID, textureUnit);
}

void TextureManager::bindTextureArrayUnlocked(int textureID, GLuint textureUnit) {
    for (auto &t : s_entries) {
        if (t.managerTextureID == textureID) {
            const TextureArrayGPU& arr = s_arrays[t.arrayIndex];

            glActiveTexture(GL_TEXTURE0 + textureUnit);
            glBindTexture(GL_TEXTURE_2D_ARRAY, arr.glHandle);
            return;
        }
    }
}


// -------------------------------------------------
// getBaseLayer / getFrameCount
// -------------------------------------------------
int TextureManager::getBaseLayer(int textureID) {
    std::lock_guard<std::mutex> lock(s_mutex);
    return getBaseLayerUnlocked(textureID);
}

int TextureManager::getArrayIndex(int textureID) {
    std::lock_guard<std::mutex> lock(s_mutex);
    for (const auto& t : s_entries)
        if (t.managerTextureID == textureID) return t.arrayIndex;
    return -1;
}

int TextureManager::getBaseLayerUnlocked(int textureID) {
    for (auto &t : s_entries) {
        if (t.managerTextureID == textureID) {
            return t.baseLayer;
        }
    }
    return -1;
}

int TextureManager::getFrameCount(int textureID) {
    std::lock_guard<std::mutex> lock(s_mutex);
    return getFrameCountUnlocked(textureID);
}

int TextureManager::getFrameCountUnlocked(int textureID) {
    for (auto &t : s_entries) {
        if (t.managerTextureID == textureID) {
            return t.frameCount;
        }
    }
    return 0;
}


// -------------------------------------------------
// reset
// -------------------------------------------------
void TextureManager::reset() {
    std::lock_guard<std::mutex> lock(s_mutex);
    for (auto &arr : s_arrays) {
        if (arr.glHandle != 0) {
            glDeleteTextures(1, &arr.glHandle);
            arr.glHandle = 0;
        }
    }

    s_arrays.clear();
    s_entries.clear();
    s_requestCache.clear();
    s_runtimeInfo.clear();
    s_pendingHandles.clear();
    // pendingUploads Queue lassen wir stehen (oder du drainst sie)

    s_nextTextureID = 0;
    // s_initialized lassen wir true
}
