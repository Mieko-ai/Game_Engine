//
// Created by Konstantin on 12.12.2026.
//

#include "GreenFloraBiom.h"

#include <algorithm>
#include <cstddef>
#include <iostream>
#include <vector>

#include "stb_image.h"

namespace {

constexpr const char* kNoiseTexturePath =
    "assets/resources/blocks/value_noise_256x256_s11377.png";

struct NoiseTexture {
    int width = 0;
    int height = 0;
    std::vector<float> values; // 0..1, zeilenweise
};

NoiseTexture loadNoiseTexture() {
    NoiseTexture texture;
    int channels = 0;
    unsigned char* pixels = stbi_load(kNoiseTexturePath, &texture.width,
                                      &texture.height, &channels, STBI_rgb);
    if (!pixels) {
        std::cerr << "[GreenFloraBiom] Noise-Textur laden fehlgeschlagen: "
                  << kNoiseTexturePath << "\n";
        return {};
    }

    const std::size_t count = static_cast<std::size_t>(texture.width) *
                              static_cast<std::size_t>(texture.height);
    texture.values.resize(count);
    for (std::size_t i = 0; i < count; ++i) {
        const unsigned char* p = pixels + i * 3;
        texture.values[i] = 0.299f * p[0] + 0.587f * p[1] + 0.114f * p[2];
    }
    stbi_image_free(pixels);

    // Die Textur ist eingefärbt: Helligkeit auf den vollen Bereich 0..1 strecken.
    const auto [low, high] =
        std::minmax_element(texture.values.begin(), texture.values.end());
    const float minValue = *low;
    const float range = std::max(*high - minValue, 1.f);
    for (float& value : texture.values) value = (value - minValue) / range;
    return texture;
}

// Positiver Modulo, damit die Textur auch bei negativen Koordinaten kachelt.
int wrap(int value, int size) {
    const int rest = value % size;
    return rest < 0 ? rest + size : rest;
}

} // namespace

float GreenFloraBiom::sampleNoiseTexture(int wx, int wz) {
    // Wird genau einmal geladen (thread-sicher), danach nur noch gelesen.
    static const NoiseTexture texture = loadNoiseTexture();
    if (texture.values.empty()) return 0.f;

    const std::size_t x = static_cast<std::size_t>(wrap(wx, texture.width));
    const std::size_t z = static_cast<std::size_t>(wrap(wz, texture.height));
    return texture.values[z * static_cast<std::size_t>(texture.width) + x];
}

BlockId GreenFloraBiom::getBlock(const Blocks& blocks,
                                 const greenFlora::Sample& sample,
                                 int wx, int wy, int wz) {
    const float noise = sampleNoiseTexture(wx, wz);


    // Nur die obersten Blöcke bekommen eine Schicht. Nicht auf exakte Gleichheit
    // prüfen: mit densityLattice > 1 liegt die sichtbare Oberfläche durch die
    // Interpolation oft ein paar Blöcke neben topBlockY.
    const int depth = sample.topBlockY - wy;
    if (sample.topBlockY < 0 || wy < sample.bottomBlockY || depth > surfaceDepth)
        return blocks.stone;

    if (wy >= snowlayer)  return blocks.snow;
    if (wy >= snowNoise)  return noise > 0.5f ? blocks.snow  : blocks.stone;
    if (wy >= stoneLayer) return blocks.stone;
    if (wy >= stoneNoise) return noise > 0.5f ? blocks.stone : blocks.grass;
    if (wy >= grassLayer) return blocks.grass;
    if (wy >= grassNoise) return noise > 0.5f ? blocks.grass : blocks.dirt;
    return blocks.dirt;
}
