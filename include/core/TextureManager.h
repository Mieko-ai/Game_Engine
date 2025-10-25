#pragma once

#include <glad/glad.h>
#include <string>
#include <vector>
#include <unordered_map>
#include <optional>

// Ein physisches Texture2DArray auf der GPU.
// Alle Layer hier drin haben exakt die gleiche Auflösung.
struct TextureArrayGPU {
    GLuint glHandle = 0;        // OpenGL Handle
    int pixelWidth = 0;
    int pixelHeight = 0;

    int maxLayers = 0;          // reservierte Layer
    int usedLayers = 0;         // schon belegte Layer
};

// Ein Eintrag für eine geladene Animation / Sprite-Gruppe.
// Das ist, was dein ECS bekommt.
struct TextureEntry {
    int managerTextureID = -1;  // public Handle
    int arrayIndex       = -1;  // welches TextureArrayGPU
    int baseLayer        = -1;  // erster Layer (Frame0)
    int frameCount       = 0;   // wie viele Frames gehören dazu
    int frameWidth       = 0;
    int frameHeight      = 0;

    std::string sourcePath;     // Pfad zum SpriteSheet
    int meshID          = -1;   // optional Mesh-Verknüpfung
};

// Key für "habe ich das schon geladen?"
struct TextureRequestKey {
    std::string path;
    int frameWidth;
    int frameHeight;
    int frameCount;

    // Für unordered_map als Key
    bool operator==(const TextureRequestKey& other) const noexcept {
        return frameWidth  == other.frameWidth  &&
               frameHeight == other.frameHeight &&
               frameCount  == other.frameCount  &&
               path        == other.path;
    }
};

// Hash für TextureRequestKey (damit wir es in unordered_map nutzen können)
struct TextureRequestKeyHash {
    std::size_t operator()(const TextureRequestKey& k) const noexcept {
        // simple kombination von Hashes
        std::hash<std::string> strHash;
        std::hash<int> intHash;
        size_t h = strHash(k.path);
        h ^= (intHash(k.frameWidth)  + 0x9e3779b97f4a7c15ULL + (h<<6) + (h>>2));
        h ^= (intHash(k.frameHeight) + 0x9e3779b97f4a7c15ULL + (h<<6) + (h>>2));
        h ^= (intHash(k.frameCount)  + 0x9e3779b97f4a7c15ULL + (h<<6) + (h>>2));
        return h;
    }
};


class TextureManager {
public:
    // Muss nach validem GL-Context einmal aufgerufen werden
    static void init();

    // Registriert/holt eine Animation aus einem SpriteSheet.
    // - path: Pfad zur PNG etc.
    // - frameWidth/frameHeight: Größe EINES Frames
    // - frameCount: wie viele Frames im Sheet (horizontal angeordnet)
    // Return:
    //  - >=0 = TextureID Handle
    //  - -1  = Fehler
    static int registerTexture(const std::string& path,
                               int frameWidth,
                               int frameHeight,
                               int frameCount);

    // Mesh-Verknüpfung setzen / holen
    static void setMeshForTexture(int textureID, int meshID);
    static int  getMeshForTexture(int textureID);

    // Zum Rendern:
    // Binde das Array, in dem diese Textur liegt, auf textureUnit
    static void bindTextureArray(int textureID, GLuint textureUnit);

    // Für Instancing:
    // baseLayer + currentFrame -> LayerIndex für sampler2DArray
    static int getBaseLayer(int textureID);
    static int getFrameCount(int textureID);

    // Komplett aufräumen (alle GL Texturen löschen, IDs verlieren Gültigkeit)
    static void reset();

private:
    // internes Laden:
    static std::vector<unsigned char> loadImageRGBA8(const std::string& path,
                                                      int& outWidth,
                                                      int& outHeight);

    // Sucht existierendes Array mit gleicher Auflösung und genug Platz.
    // Falls keins vorhanden ist -> neues Array erzeugen.
    // return: index in s_arrays oder -1 bei Fehler
    static int findOrCreateArray(int frameWidth,
                                 int frameHeight,
                                 int framesNeeded);

    // Schiebt alle Frames (0..frameCount-1) ins Texture2DArray ab layerStart.
    // Das SpriteSheet wird in einzelne Frames geschnitten.
    static void uploadFramesToArray(TextureArrayGPU& array,
                                    const unsigned char* fullSheetPixels,
                                    int sheetWidth,
                                    int sheetHeight,
                                    int frameWidth,
                                    int frameHeight,
                                    int frameCount,
                                    int dstStartLayer);

    // Prüft Duplikat:
    // Haben wir diese Kombi path+frameSize+frameCount schon registriert?
    // return: vorhandene TextureID oder std::nullopt
    static std::optional<int> findExistingTextureID(const TextureRequestKey& key);

private:
    static bool s_initialized;
    static int  s_nextTextureID;

    static int  s_maxTextureSize;     // GL_MAX_TEXTURE_SIZE
    static int  s_maxArrayLayers;     // GL_MAX_ARRAY_TEXTURE_LAYERS

    static std::vector<TextureArrayGPU> s_arrays;
    static std::vector<TextureEntry>    s_entries;

    // Cache damit wir nicht doppelt laden
    static std::unordered_map<TextureRequestKey, int, TextureRequestKeyHash> s_requestCache;
};
