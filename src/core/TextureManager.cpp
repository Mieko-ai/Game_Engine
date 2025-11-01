#include "core/TextureManager.h"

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
                                                 int meshID)
{
    assert(s_initialized);

    // Baue den eindeutigen Key für diese Textur-Anfrage (Spritesheet + Aufteilung)
    TextureRequestKey requestKey{
        path,
        frameWidth,
        frameHeight,
        frameCount
    };

    // ------------------------------------------------------------
    // 0) FINALER HANDLE SCHON BEKANNT?
    //    Heißt: Diese Kombi (path,w,h,frames) ist fertig auf der GPU
    //    und wir haben bereits einen stabilen Handle dafür erzeugt.
    //
    //    -> Dann geben wir IMMER den gleichen Handle zurück.
    //       Kein neuer Handle, kein neuer UploadJob.
    // ------------------------------------------------------------
    {
        auto itFinal = s_finalHandles.find(requestKey);
        if (itFinal != s_finalHandles.end()) {
            TextureHandle existingHandle = itFinal->second;

            // meshID ggf. nachtragen (falls wir sie jetzt kennen)
            if (meshID >= 0 &&
                existingHandle >= 0 &&
                existingHandle < (int)s_runtimeInfo.size())
            {
                s_runtimeInfo[existingHandle].meshID = meshID;
            }

            return existingHandle;
        }
    }

    // ------------------------------------------------------------
    // 1) TEXTUR SCHON FINAL AUF GPU, ABER NOCH KEIN HANDLE ANGELEGT?
    //
    //    Kann passieren wenn:
    //    - Die Textur z.B. über registerTexture() synchron geladen wurde,
    //      bevor je ein Handle angefordert wurde.
    //
    //    Dann existiert zwar schon eine TextureID (GPU fertig),
    //    aber wir haben noch keinen Runtime-Handle in s_runtimeInfo
    //    und keinen Eintrag in s_finalHandles.
    //
    //    Lösung: wir erstellen EINMAL den Handle und cachen ihn
    //    in s_finalHandles[requestKey].
    // ------------------------------------------------------------
    if (auto existingTexID = findExistingTextureID(requestKey)) {
        TextureHandle newHandle = (TextureHandle)s_runtimeInfo.size();

        TextureRuntimeInfo runtimeInfo;
        runtimeInfo.textureID  = *existingTexID;                 // schon auf GPU
        runtimeInfo.baseLayer  = getBaseLayer(*existingTexID);   // Startlayer im Array
        runtimeInfo.frameCount = getFrameCount(*existingTexID);  // Anim-Länge
        runtimeInfo.meshID     = meshID;                         // kann -1 sein

        s_runtimeInfo.push_back(runtimeInfo);

        // Mesh zuordnen (optional)
        if (meshID >= 0) {
            setMeshForTexture(*existingTexID, meshID);
        }

        // Ab jetzt ist dieser Handle der offizielle Handle für requestKey
        s_finalHandles[requestKey] = newHandle;

        return newHandle;
    }

    // ------------------------------------------------------------
    // 2) LÄDT SCHON JEMAND DIESE TEXTUR?
    //
    //    Das heißt: es gibt noch keinen fertigen Upload,
    //    aber ein anderer Thread/Entity hat die gleiche Anfrage gestellt
    //    und ein UploadJob liegt bereits in der Queue.
    //
    //    Dann nutzen wir denselben Handle (kein neuer UploadJob,
    //    kein neuer Handle, nichts).
    // ------------------------------------------------------------
    {
        auto itPending = s_pendingHandles.find(requestKey);
        if (itPending != s_pendingHandles.end()) {
            TextureHandle pendingHandle = itPending->second;

            // meshID ggf. nachtragen
            if (meshID >= 0 &&
                pendingHandle >= 0 &&
                pendingHandle < (int)s_runtimeInfo.size())
            {
                s_runtimeInfo[pendingHandle].meshID = meshID;
            }

            return pendingHandle;
        }
    }

    // ------------------------------------------------------------
    // 3) GARNICHTS EXISTIERT -> WIR MÜSSEN LADEN (CPU) UND JOB BAUEN
    //
    //    Das hier erzeugt den allerersten Handle für diese Textur.
    //    Dieser Handle wird später (in processPendingUploads)
    //    finalisiert und dann in s_finalHandles gemappt.
    // ------------------------------------------------------------

    int sheetPixelWidth  = 0;
    int sheetPixelHeight = 0;

    // Bilddaten (RGBA8) vom SpriteSheet laden (blocking, CPU)
    std::vector<unsigned char> decodedPixelsRGBA =
        loadImageRGBA8(path, sheetPixelWidth, sheetPixelHeight);

    if (decodedPixelsRGBA.empty()) {
        // Laden ist fehlgeschlagen.
        // Wir geben trotzdem einen "invalid handle" zurück,
        // damit das aufruferseitig erkennbar ist.
        TextureHandle invalidHandle = (TextureHandle)s_runtimeInfo.size();

        TextureRuntimeInfo failedInfo;
        failedInfo.textureID  = -1;  // niemals gültig
        failedInfo.baseLayer  = -1;
        failedInfo.frameCount = 0;
        failedInfo.meshID     = -1;

        s_runtimeInfo.push_back(failedInfo);

        // NICHT in pendingHandles oder finalHandles eintragen,
        // weil das Asset nicht valide ist.
        return invalidHandle;
    }

    // Neuen Handle anlegen. Der ist ab jetzt stabil für diese Anfrage.
    TextureHandle newHandle = (TextureHandle)s_runtimeInfo.size();

    TextureRuntimeInfo runtimeInfo;
    runtimeInfo.textureID  = -1;                 // noch nicht hochgeladen
    runtimeInfo.baseLayer  = -1;
    runtimeInfo.frameCount = frameCount;         // Animation-Länge kennen wir schon
    runtimeInfo.meshID     = meshID;             // kann -1 sein
    s_runtimeInfo.push_back(runtimeInfo);

    // UploadJob für den Render-Thread vorbereiten
    TextureUploadJob uploadJob;
    uploadJob.handle          = newHandle;
    uploadJob.sourcePath      = path;
    uploadJob.frameWidth      = frameWidth;
    uploadJob.frameHeight     = frameHeight;
    uploadJob.frameCount      = frameCount;
    uploadJob.fullSheetPixels = std::move(decodedPixelsRGBA);
    uploadJob.sheetWidth      = sheetPixelWidth;
    uploadJob.sheetHeight     = sheetPixelHeight;
    uploadJob.meshID          = meshID;

    // Job in die thread-sichere Queue schieben.
    // Der Render-Thread holt das später via processPendingUploads()
    s_pendingUploads.push(std::move(uploadJob));

    // Merken: diese Anfrage ist jetzt "pending".
    // Bis zum Upload kriegt jeder weitere gleiche Request diesen Handle.
    s_pendingHandles[requestKey] = newHandle;

    std::cout << "Handle: " << newHandle << " " << path << "\n";

    return newHandle;
}



// -------------------------------------------------
// loadImageRGBA8
// -------------------------------------------------
std::vector<unsigned char> TextureManager::loadImageRGBA8(
        const std::string& path,
        int& outWidth,
        int& outHeight)
{
    stbi_set_flip_vertically_on_load(true);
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
    std::memcpy(pixels.data(), data, pixelBytes);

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
                                      int framesNeeded)
{
    assert(s_initialized && "TextureManager::init() muss vorher laufen");

    if (frameWidth  > s_maxTextureSize ||
        frameHeight > s_maxTextureSize) {
        std::cerr << "[TextureManager] Frame (" << frameWidth << "x" << frameHeight
                  << ") über GPU Limit (" << s_maxTextureSize << ")\n";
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
            arr.pixelHeight == frameHeight) {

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

    int reserveLayers = std::min(s_maxArrayLayers, 256);
    if (reserveLayers < framesNeeded) {
        reserveLayers = framesNeeded;
    }

    newArr.maxLayers  = reserveLayers;
    newArr.usedLayers = 0;

    glTexImage3D(
        GL_TEXTURE_2D_ARRAY,
        0,
        GL_RGBA8,
        frameWidth,
        frameHeight,
        reserveLayers,
        0,
        GL_RGBA,
        GL_UNSIGNED_BYTE,
        nullptr
    );

    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

    s_arrays.push_back(newArr);
    return (int)s_arrays.size() - 1;
}


// -------------------------------------------------
// isTextureReady / getters via Handle
// -------------------------------------------------
bool TextureManager::isTextureReady(TextureHandle handle) {
    if (handle < 0 || handle >= (int)s_runtimeInfo.size()) return false;
    return s_runtimeInfo[handle].textureID >= 0;
}

int TextureManager::getTextureIDFromHandle(TextureHandle handle) {
    if (!isTextureReady(handle)) return -1;
    return s_runtimeInfo[handle].textureID;
}

int TextureManager::getBaseLayerFromHandle(TextureHandle handle) {
    if (!isTextureReady(handle)) return -1;
    return s_runtimeInfo[handle].baseLayer;
}

int TextureManager::getFrameCountFromHandle(TextureHandle handle) {
    if (!isTextureReady(handle)) return 0;
    return s_runtimeInfo[handle].frameCount;
}

void TextureManager::bindFromHandle(TextureHandle handle, GLuint textureUnit) {
    if (!isTextureReady(handle)) return;

    int texID = s_runtimeInfo[handle].textureID;
    bindTextureArray(texID, textureUnit);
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

    for (int i = 0; i < frameCount; i++) {
        int frameX = i * frameWidth;
        int frameY = 0;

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
int TextureManager::registerTexture(const std::string& path,
                                    int frameWidth,
                                    int frameHeight,
                                    int frameCount)
{
    assert(s_initialized && "TextureManager::init() wurde nicht aufgerufen");

    TextureRequestKey reqKey{path, frameWidth, frameHeight, frameCount};
    if (auto existing = findExistingTextureID(reqKey)) {
        return *existing;
    }

    int sheetW = 0;
    int sheetH = 0;
    std::vector<unsigned char> pixels = loadImageRGBA8(path, sheetW, sheetH);
    if (pixels.empty()) {
        return -1;
    }

    if (sheetW < frameWidth * frameCount || sheetH < frameHeight) {
        std::cerr << "[TextureManager] WARN: Sheet-Auflösung kleiner als erwartet. "
                  << "Sheet(" << sheetW << "x" << sheetH << ") "
                  << "Frames(" << frameWidth << "x" << frameHeight
                  << " * " << frameCount << ")\n";
    }

    int arrayIdx = findOrCreateArray(frameWidth, frameHeight, frameCount);
    if (arrayIdx < 0) {
        std::cerr << "[TextureManager] Konnte kein TextureArray bekommen\n";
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
                                         int meshID)
{
    TextureRequestKey reqKey{path, frameWidth, frameHeight, frameCount};
    if (auto existing = findExistingTextureID(reqKey)) {
        if (meshID >= 0) {
            setMeshForTexture(*existing, meshID);
        }
        return *existing;
    }

    int arrayIdx = findOrCreateArray(frameWidth, frameHeight, frameCount);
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
        int texID = finalizeTextureOnGPU(
            job.sourcePath,
            job.frameWidth,
            job.frameHeight,
            job.frameCount,
            job.fullSheetPixels,
            job.sheetWidth,
            job.sheetHeight,
            job.meshID
        );

        if (texID >= 0) {
            createdTextureIDs.push_back(texID);

            TextureRuntimeInfo &info = s_runtimeInfo[job.handle];
            info.textureID  = texID;
            info.baseLayer  = getBaseLayer(texID);
            info.frameCount = getFrameCount(texID);
            info.meshID     = job.meshID;

            TextureRequestKey finishedKey{
                job.sourcePath,
                job.frameWidth,
                job.frameHeight,
                job.frameCount
            };

            // jetzt ist diese Kombi final -> merken
            s_finalHandles[finishedKey] = job.handle;

            TextureRequestKey reqKey{
                job.sourcePath,
                job.frameWidth,
                job.frameHeight,
                job.frameCount
            };
            auto it = s_pendingHandles.find(reqKey);
            if (it != s_pendingHandles.end()) {
                if (it->second == job.handle) {
                    s_pendingHandles.erase(it);
                }
            }
        }
    }

    jobs.clear();

    return createdTextureIDs;
}


// -------------------------------------------------
// Mesh-Verknüpfung
// -------------------------------------------------
void TextureManager::setMeshForTexture(int textureID, int meshID) {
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
    for (auto &t : s_entries) {
        if (t.managerTextureID == textureID) {
            return t.baseLayer;
        }
    }
    return -1;
}

int TextureManager::getFrameCount(int textureID) {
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
