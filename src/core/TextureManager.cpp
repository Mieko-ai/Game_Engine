
#define STB_IMAGE_IMPLEMENTATION
#include "core/TextureManager.h"

#include "stb_image.h"

#include <iostream>
#include <cassert>
#include <cstring> // memcpy
#include <algorithm>

// -------- static storage -------
bool TextureManager::s_initialized = false;
int  TextureManager::s_nextTextureID = 0;

int  TextureManager::s_maxTextureSize   = 0;
int  TextureManager::s_maxArrayLayers   = 0;

std::vector<TextureArrayGPU> TextureManager::s_arrays;
std::vector<TextureEntry>    TextureManager::s_entries;

std::unordered_map<TextureRequestKey, int, TextureRequestKeyHash> TextureManager::s_requestCache;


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
}


// -------------------------------------------------
// loadImageRGBA8
// Liest ein Bild (z.B. PNG) in RGBA8 in einen std::vector
// -------------------------------------------------
std::vector<unsigned char> TextureManager::loadImageRGBA8(
        const std::string& path,
        int& outWidth,
        int& outHeight)
{
    stbi_set_flip_vertically_on_load(false); // oder true wenn du willst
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
// Guckt, ob das SpriteSheet unter denselben Parametern schon geladen wurde
// -------------------------------------------------
std::optional<int> TextureManager::findExistingTextureID(const TextureRequestKey& key) {
    auto it = s_requestCache.find(key);
    if (it != s_requestCache.end()) {
        return it->second; // TextureID
    }
    return std::nullopt;
}


// -------------------------------------------------
// findOrCreateArray
// Sucht ein Texture2DArray mit passender Auflösung und genug freien Layern.
// Sonst erstellt es ein neues Array und reserviert Layer.
// -------------------------------------------------
int TextureManager::findOrCreateArray(int frameWidth,
                                      int frameHeight,
                                      int framesNeeded)
{
    assert(s_initialized && "TextureManager::init() muss vorher laufen");

    // GPU Limits checken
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

    // Versuchen, vorhandenes Array mit gleicher Auflösung zu nehmen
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

    // Neues Array bauen
    TextureArrayGPU newArr{};
    glGenTextures(1, &newArr.glHandle);
    glBindTexture(GL_TEXTURE_2D_ARRAY, newArr.glHandle);

    newArr.pixelWidth  = frameWidth;
    newArr.pixelHeight = frameHeight;

    // Strategie: reserviere einen Block Layer.
    int reserveLayers = std::min(s_maxArrayLayers, 256);
    if (reserveLayers < framesNeeded) {
        reserveLayers = framesNeeded;
    }

    newArr.maxLayers  = reserveLayers;
    newArr.usedLayers = 0;

    // Speicher auf GPU allokieren
    glTexImage3D(
        GL_TEXTURE_2D_ARRAY,
        0,
        GL_RGBA8,           // GPU-intern
        frameWidth,
        frameHeight,
        reserveLayers,      // Tiefe = Anzahl Layer
        0,
        GL_RGBA,            // Format der Quelldaten
        GL_UNSIGNED_BYTE,
        nullptr             // erstmal leer
    );

    // Default Sampling / Wrapping
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

    s_arrays.push_back(newArr);
    return (int)s_arrays.size() - 1;
}


// -------------------------------------------------
// uploadFramesToArray
// Schneidet einzelne Frames raus und lädt sie als einzelne Layer ins Array
// Annahme: das SpriteSheet hat frameCount Frames nebeneinander in EINER Reihe
// sheetWidth muss >= frameWidth * frameCount sein
// sheetHeight muss >= frameHeight sein
//
// Achtung: Wir kopieren Frame i -> Layer (dstStartLayer + i)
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

    const int bytesPerPixel = 4; // RGBA8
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

        // Wir bauen für diesen Frame einen zusammenhängenden Block (width*height*4 Byte)
        // weil glTexSubImage3D einen Pointer auf contiguous Memory erwartet.
        std::vector<unsigned char> oneFramePixels;
        oneFramePixels.resize((size_t)frameWidth * (size_t)frameHeight * bytesPerPixel);

        for (int row = 0; row < frameHeight; row++) {
            const unsigned char* srcRow = fullSheetPixels
                                          + ( (frameY + row) * sheetStride )
                                          + ( frameX * bytesPerPixel );

            unsigned char* dstRow = oneFramePixels.data()
                                          + ( row * frameWidth * bytesPerPixel );

            std::memcpy(dstRow, srcRow, (size_t)frameWidth * bytesPerPixel);
        }

        // Diesen Frame als einzelnes Layer hochladen
        glTexSubImage3D(
            GL_TEXTURE_2D_ARRAY,
            0, // mip level
            0, // xoffset
            0, // yoffset
            dstStartLayer + i, // layer offset
            frameWidth,
            frameHeight,
            1, // depth (1 Layer)
            GL_RGBA,
            GL_UNSIGNED_BYTE,
            oneFramePixels.data()
        );
    }

    // Mipmaps neu generieren für das ganze Array
    glGenerateMipmap(GL_TEXTURE_2D_ARRAY);
}


// -------------------------------------------------
// registerTexture
// 1. Schauen ob schon vorhanden (duplikat-check s_requestCache)
// 2. Wenn nein:
//    - Bild laden
//    - Array finden/erstellen
//    - Frames reinladen
//    - Entry erzeugen
//    - Cache aktualisieren
// -------------------------------------------------
int TextureManager::registerTexture(const std::string& path,
                                    int frameWidth,
                                    int frameHeight,
                                    int frameCount)
{
    assert(s_initialized && "TextureManager::init() wurde nicht aufgerufen");

    // Dup-Check zuerst
    TextureRequestKey reqKey{path, frameWidth, frameHeight, frameCount};
    if (auto existing = findExistingTextureID(reqKey)) {
        // Bereits registriert -> gleiche ID zurück
        return *existing;
    }

    // Bild laden
    int sheetW = 0;
    int sheetH = 0;
    std::vector<unsigned char> pixels = loadImageRGBA8(path, sheetW, sheetH);
    if (pixels.empty()) {
        return -1;
    }

    // Basic Validate:
    // Wir erwarten klassisch: Frames horizontal nebeneinander.
    // Das heißt sheetW >= frameWidth * frameCount und sheetH >= frameHeight
    if (sheetW < frameWidth * frameCount || sheetH < frameHeight) {
        std::cerr << "[TextureManager] WARN: Sheet-Auflösung kleiner als erwartet. "
                     "Sheet(" << sheetW << "x" << sheetH << ") "
                     "Frames(" << frameWidth << "x" << frameHeight
                  << " * " << frameCount << ")\n";
        // Wir machen weiter, weil wir robust sein wollen, aber Hinweis ist da.
    }

    // Array holen oder machen
    int arrayIdx = findOrCreateArray(frameWidth, frameHeight, frameCount);
    if (arrayIdx < 0) {
        std::cerr << "[TextureManager] Konnte kein TextureArray bekommen\n";
        return -1;
    }

    TextureArrayGPU& arr = s_arrays[arrayIdx];

    // Wo fangen wir an zu schreiben?
    int baseLayer = arr.usedLayers;

    // Frames hochladen (SpriteSheet -> einzelne Layer)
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

    // Layer-Verbrauch erhöhen
    arr.usedLayers += frameCount;

    // Entry erzeugen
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

    // Cache updaten, damit gleicher Request wieder dieselbe ID kriegt
    s_requestCache[reqKey] = outID;

    return outID;
}


// -------------------------------------------------
// Mesh-Verknüpfung
// -------------------------------------------------
void TextureManager::setMeshForTexture(int textureID, int meshID) {
    for (auto &t : s_entries) {
        if (t.managerTextureID == textureID) {
            t.meshID = meshID;
            return;
        }
    }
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
// killt alle GL Texturen, räumt alles auf
// -------------------------------------------------
void TextureManager::reset() {
    // GPU Texturen löschen
    for (auto &arr : s_arrays) {
        if (arr.glHandle != 0) {
            glDeleteTextures(1, &arr.glHandle);
            arr.glHandle = 0;
        }
    }

    s_arrays.clear();
    s_entries.clear();
    s_requestCache.clear();

    s_nextTextureID = 0;
    // s_initialized lassen wir true,
    // weil das GL-Limit sich nicht geändert hat.
}
