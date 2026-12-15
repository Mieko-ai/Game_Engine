#pragma once

#include <glad/glad.h>
#include <string>
#include <vector>
#include <unordered_map>
#include <optional>
#include <mutex>

#include "core/ThreadSafeQueue.h"


// -----------------------------------------------------------------------------
// GPU Texture Array: Ein echtes GL_TEXTURE_2D_ARRAY auf der GPU
// -----------------------------------------------------------------------------
struct TextureArrayGPU {
    GLuint glHandle = 0;        // OpenGL Handle
    int pixelWidth = 0;
    int pixelHeight = 0;
    bool srgb = false;
    GLint minFilter = GL_NEAREST;
    GLint magFilter = GL_NEAREST;
    GLint wrapS = GL_CLAMP_TO_EDGE;
    GLint wrapT = GL_CLAMP_TO_EDGE;

    int maxLayers = 0;          // reservierte Layer
    int usedLayers = 0;         // schon belegte Layer
};

// Stabiler Handle, den der Loader sofort zurückbekommt
using TextureHandle = int;

// RuntimeInfo pro Handle (wird fertig befüllt, wenn Upload passiert ist)
struct TextureRuntimeInfo {
    int textureID   = -1;   // managerTextureID, -1 = nicht fertig
    int baseLayer   = -1;   // Startlayer im Array
    int frameCount  = 0;    // Animationslänge
    int meshID      = -1;   // zugewiesenes Mesh (optional)
};

// Ein Eintrag für eine fertige (GPU-seitige) Textur-Animation
struct TextureEntry {
    int managerTextureID = -1;  // interne ID für diese Texturgruppe
    int arrayIndex       = -1;  // Index in s_arrays
    int baseLayer        = -1;  // erster Layer dieser Animation
    int frameCount       = 0;
    int frameWidth       = 0;
    int frameHeight      = 0;

    std::string sourcePath;
    int meshID          = -1;
};

// Job vom Loader-Thread zum Render-Thread
struct TextureUploadJob {
    int handle = -1;            // zu welchem Handle gehört das
    std::string sourcePath;
    int frameWidth  = 0;
    int frameHeight = 0;
    int frameCount  = 0;

    std::vector<unsigned char> fullSheetPixels;
    int sheetWidth  = 0;
    int sheetHeight = 0;

    int meshID = -1;
    bool flipVertically = true;
    bool srgb = false;
    GLint minFilter = GL_NEAREST;
    GLint magFilter = GL_NEAREST;
    GLint wrapS = GL_CLAMP_TO_EDGE;
    GLint wrapT = GL_CLAMP_TO_EDGE;
};

// Key um Texturen eindeutig zu identifizieren
struct TextureRequestKey {
    std::string path;
    int frameWidth;
    int frameHeight;
    int frameCount;
    bool flipVertically = true;
    bool srgb = false;
    GLint minFilter = GL_NEAREST;
    GLint magFilter = GL_NEAREST;
    GLint wrapS = GL_CLAMP_TO_EDGE;
    GLint wrapT = GL_CLAMP_TO_EDGE;

    bool operator==(const TextureRequestKey& other) const noexcept {
        return frameWidth  == other.frameWidth  &&
               frameHeight == other.frameHeight &&
               frameCount  == other.frameCount  &&
               flipVertically == other.flipVertically &&
               srgb        == other.srgb &&
               minFilter   == other.minFilter &&
               magFilter   == other.magFilter &&
               wrapS       == other.wrapS &&
               wrapT       == other.wrapT &&
               path        == other.path;
    }
};

// Hash für TextureRequestKey (für unordered_map)
struct TextureRequestKeyHash {
    std::size_t operator()(const TextureRequestKey& k) const noexcept {
        std::hash<std::string> strHash;
        std::hash<int> intHash;
        size_t h = strHash(k.path);
        h ^= (intHash(k.frameWidth)  + 0x9e3779b97f4a7c15ULL + (h<<6) + (h>>2));
        h ^= (intHash(k.frameHeight) + 0x9e3779b97f4a7c15ULL + (h<<6) + (h>>2));
        h ^= (intHash(k.frameCount)  + 0x9e3779b97f4a7c15ULL + (h<<6) + (h>>2));
        h ^= (std::hash<bool>{}(k.flipVertically) + 0x9e3779b97f4a7c15ULL + (h<<6) + (h>>2));
        h ^= (std::hash<bool>{}(k.srgb) + 0x9e3779b97f4a7c15ULL + (h<<6) + (h>>2));
        h ^= (intHash(k.minFilter) + 0x9e3779b97f4a7c15ULL + (h<<6) + (h>>2));
        h ^= (intHash(k.magFilter) + 0x9e3779b97f4a7c15ULL + (h<<6) + (h>>2));
        h ^= (intHash(k.wrapS) + 0x9e3779b97f4a7c15ULL + (h<<6) + (h>>2));
        h ^= (intHash(k.wrapT) + 0x9e3779b97f4a7c15ULL + (h<<6) + (h>>2));
        return h;
    }
};


class TextureManager {
public:
    // Muss nach GL-Context einmal aufgerufen werden
    static void init();

    // Loader-Thread: SpriteSheet anf/*/ragen (CPU-dekodieren, Job enqueuen)
    // Gibt sofort einen stabilen Handle zurück, den du am Entity speichern kannst
    static TextureHandle enqueueLoadRequest(const std::string& path,
                                            int frameWidth,
                                            int frameHeight,
                                            int frameCount,
                                            int meshID = -1,
                                            bool flipVertically = true,
                                            bool srgb = false,
                                            GLint minFilter = GL_NEAREST,
                                            GLint magFilter = GL_NEAREST,
                                            GLint wrapS = GL_CLAMP_TO_EDGE,
                                            GLint wrapT = GL_CLAMP_TO_EDGE);

    // Loader-thread helper for a regular image (one frame): obtains dimensions
    // from the image header and routes it through the existing texture-array queue.
    static TextureHandle enqueueImageLoadRequest(const std::string& path,
                                                 bool flipVertically = true,
                                                 bool srgb = false,
                                                 GLint minFilter = GL_LINEAR_MIPMAP_LINEAR,
                                                 GLint magFilter = GL_LINEAR,
                                                 GLint wrapS = GL_REPEAT,
                                                 GLint wrapT = GL_REPEAT);

    // Render-Thread: am Frame-Ende aufrufen.
    // Nimmt alle pending UploadJobs, macht den echten GL-Upload.
    // Liefert Liste der neu (bzw. final) erstellten textureIDs.
    static std::vector<int> processPendingUploads();

    // Blocking / sync load für Bootstrapping (nur im Renderthread benutzen!)
    static int registerTexture(const std::string& path,
                               int frameWidth,
                               int frameHeight,
                               int frameCount);

    // Mesh-Verknüpfung
    static void setMeshForTexture(int textureID, int meshID);
    static int  getMeshForTexture(int textureID);

    // Zum Rendern
    static void bindTextureArray(int textureID, GLuint textureUnit);

    // Index des GL-Arrays, in dem die Textur liegt (-1 = unbekannt). Zwei Texturen
    // sind nur dann ueber EINEN sampler2DArray erreichbar, wenn er gleich ist.
    static int getArrayIndex(int textureID);

    // Infos über fertige TextureIDs
    static int getBaseLayer(int textureID);
    static int getFrameCount(int textureID);

    // Handle-Zugriff für Renderer/ECS
    static bool isTextureReady(TextureHandle handle);
    static int  getTextureIDFromHandle(TextureHandle handle);
    static int  getBaseLayerFromHandle(TextureHandle handle);
    static int  getFrameCountFromHandle(TextureHandle handle);
    static void bindFromHandle(TextureHandle handle, GLuint textureUnit);

    static void reset();

    static bool isInitialized() { return s_initialized; }  // ✅ Getter

private:
    // CPU-seitiges Laden (stb_image)
    static std::vector<unsigned char> loadImageRGBA8(const std::string& path,
                                                     int& outWidth,
                                                     int& outHeight,
                                                     bool flipVertically);

    // Prüft ob Request schon final existiert
    static std::optional<int> findExistingTextureID(const TextureRequestKey& key);

    // Holt/erstellt ein passendes GL_TEXTURE_2D_ARRAY
    static int findOrCreateArray(int frameWidth,
                                 int frameHeight,
                                 int framesNeeded,
                                 bool srgb,
                                 GLint minFilter,
                                 GLint magFilter,
                                 GLint wrapS,
                                 GLint wrapT);

    // Schneidet SpriteSheet in einzelne Frames und lädt sie Schicht für Schicht in Array
    static void uploadFramesToArray(TextureArrayGPU& array,
                                    const unsigned char* fullSheetPixels,
                                    int sheetWidth,
                                    int sheetHeight,
                                    int frameWidth,
                                    int frameHeight,
                                    int frameCount,
                                    int dstStartLayer);

    // Finalisiert eine Texturgruppe auf der GPU (Render-Thread)
    static int finalizeTextureOnGPU(const std::string& path,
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
                                    GLint wrapT);

private:
    // globaler Zustand
    static bool s_initialized;

    static int  s_nextTextureID;

    static int  s_maxTextureSize;
    static int  s_maxArrayLayers;

    // alle Texture2DArray-Objekte auf der GPU
    static std::vector<TextureArrayGPU> s_arrays;

    // alle fertigen Textur-Einträge (jedes entspricht einer Animation)
    static std::vector<TextureEntry>    s_entries;

    // fertige (finalisierte) Texturen:
    // map (path, frameW, frameH, frameCount) -> managerTextureID
    static std::unordered_map<TextureRequestKey, int, TextureRequestKeyHash> s_requestCache;

    // RuntimeInfo zu jedem Handle (Handle = Index in diesem Vektor)
    static std::vector<TextureRuntimeInfo> s_runtimeInfo;

    // UploadJobs vom Loader, die der Renderthread am Frameende hochlädt
    static ThreadSafeQueue<TextureUploadJob> s_pendingUploads;

    // Noch-nicht-fertige Texturen:
    // map (path, frameW, frameH, frameCount) -> Handle
    // verhindert doppelte Loads während die erste noch lädt
    static std::unordered_map<TextureRequestKey, TextureHandle, TextureRequestKeyHash> s_pendingHandles;
    static std::unordered_map<TextureRequestKey, TextureHandle, TextureRequestKeyHash> s_finalHandles;

    static std::mutex s_mutex;

    static std::optional<TextureRuntimeInfo> getRuntimeInfo(TextureHandle handle);

    static void setMeshForTextureUnlocked(int textureID, int meshID);
    static int  getMeshForTextureUnlocked(int textureID);
    static int  getBaseLayerUnlocked(int textureID);
    static int  getFrameCountUnlocked(int textureID);
    static void bindTextureArrayUnlocked(int textureID, GLuint textureUnit);
};
