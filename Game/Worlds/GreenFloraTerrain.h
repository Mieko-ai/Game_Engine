#pragma once

#include "FastNoiseLite.h"
#include "core/JsonParser.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace greenFlora {

// Terrain-Generator für die GreenFlora-Welt. Flecs-Objekte werden chunkweise ergänzt.
struct Sample {
    float density = -1.f; // > 0 = Stein, <= 0 = Luft
    // Auch für Luft über/unter einer Insel gesetzt; -1 = keine Insel in der Spalte.
    int topBlockY = -1;    // oberster fester Block der passenden Inselspalte
    int bottomBlockY = -1; // unterster fester Block der passenden Inselspalte
};

struct NoiseInfo {
    int noiseType = FastNoiseLite::NoiseType_OpenSimplex2;
    int seed = 0;
    float frequency = 0.01f;
    float weight = 1.f;
};

struct NoiseLayer {
    FastNoiseLite noise;
    float frequency = 0.01f;
    float weight = 1.f;
};

struct Island {
    float x = 0.f;
    float z = 0.f;
    float radius = 90.f;
    float baseY = 135.f;
    float angle = 0.f;
    float spikeDepth = 40.f;
    int spikeCount = 4;
    int secondaryPeakCount = 1;
    int ridgeCount = 5;
    float shapeScaleX = 1.f;
    float shapeScaleZ = 1.f;
    float noiseOffsetX = 0.f;
    float noiseOffsetZ = 0.f;
    float peakOffsetX = 0.f;
    float peakOffsetZ = 0.f;
    float peakHeight = 80.f;
    float secondaryPeakScale = 0.45f;
    float secondaryPeakAngle = 0.f;
    float peakSharpness = 3.f;
    float plateauHeight = 30.f;
    float rangeStart = 0.20f;
    float plateauEnd = 0.75f;
    float rangeHeight = 16.f;
    float valleyDepth = 28.f;
    float valleyWidth = 0.06f;
    float edgeRoughness = 16.f;
    bool isStartIsland = false;
};

struct IslandColumn {
    float edgeDistance = -1.f;
    float topY = -1000.f;
    float bottomY = -1000.f;
    int topBlockY = -1;
    int bottomBlockY = -1;
    bool valid = false;
};

struct TerrainColumn {
    float x = 0.f;
    float z = 0.f;
    int step = 0;
    uint32_t noiseRevision = 0;
    bool valid = false;
    std::array<IslandColumn, 9> islands{};
};

// Diese Werte steuern den Abstand, die Größen und die Höhen aller Inseln.
constexpr float kIslandSpacing = 850.f;       // Abstand zwischen den Inselzentren
constexpr float kLargestIsland = 355.f;        // größter Radius inklusive Form und Randnoise
constexpr float kIslandCenterHeight = 130.f;   // mittlere Höhe der Inseloberseiten
constexpr float kIslandHeightVariation = 8.f;  // zufällige Höhenabweichung pro Insel
constexpr float kCliffHeight = 12.f;           // Mindestdicke am Inselrand
constexpr float kHillsHeight = 10.f;            // Höhe der sanften Hügel
constexpr float kOuterHillsHeight = 18.f;       // zusätzliche Hügel am Inselrand
constexpr float kUnderRootHeight = 20.f;        // Tiefe der zerklüfteten Unterseitenrippen

inline uint32_t hash(uint32_t x, uint32_t z, uint32_t seed) {
    uint32_t value = seed ^ (x * 0x9E3779B9u) ^ (z * 0x85EBCA6Bu);
    value ^= value >> 16;
    value *= 0x7FEB352Du;
    value ^= value >> 15;
    value *= 0x846CA68Bu;
    value ^= value >> 16;
    return value;
}

inline float random01(uint32_t value) {
    return static_cast<float>(value & 0x00FFFFFFu) / 16777215.f;
}

inline std::vector<NoiseInfo> getNoiseTypes(const std::string& path,
                                           const std::string& settingName) {
    std::vector<NoiseInfo> result;
    const json::NodePtr root = json::parseFile(path);
    if (!root) return result;

    const auto setting = root->obj.find(settingName);
    if (setting == root->obj.end() || !setting->second) return result;

    for (const json::NodePtr& item : setting->second->arr) {
        if (!item) continue;
        const auto noiseType = item->obj.find("noiseType");
        const auto seed = item->obj.find("seed");
        const auto frequency = item->obj.find("frequency");
        const auto weight = item->obj.find("weight");
        if (noiseType == item->obj.end() || seed == item->obj.end() ||
            frequency == item->obj.end() || weight == item->obj.end())
            continue;

        result.push_back(NoiseInfo{
            static_cast<int>(noiseType->second->n),
            static_cast<int>(seed->second->n),
            static_cast<float>(frequency->second->n),
            static_cast<float>(weight->second->n)
        });
    }
    return result;
}

inline std::vector<NoiseLayer> loadNoiseLayers(const std::string& settingName) {
    std::vector<NoiseInfo> infos;
    try {
        infos = getNoiseTypes("assets/world/worldconfiguration.json", settingName);
    } catch (...) {
        // Fallbackwerte lassen die Welt auch mit einer fehlenden JSON-Datei starten.
    }

    if (infos.empty()) {
        infos.push_back(NoiseInfo{FastNoiseLite::NoiseType_OpenSimplex2,
                                  settingName == "NoiseMask" ? 9031 : 1404,
                                  settingName == "NoiseMask" ? 0.008f : 0.004f,
                                  1.f});
    }

    std::vector<NoiseLayer> layers;
    layers.reserve(infos.size());
    for (const NoiseInfo& info : infos) {
        NoiseLayer layer;
        layer.noise.SetSeed(info.seed);
        layer.noise.SetNoiseType(static_cast<FastNoiseLite::NoiseType>(info.noiseType));
        layer.noise.SetFrequency(info.frequency);
        if (settingName == "MountainNoise") {
            layer.noise.SetFractalType(FastNoiseLite::FractalType_Ridged);
            layer.noise.SetFractalOctaves(4);
            layer.noise.SetFractalLacunarity(2.f);
            layer.noise.SetFractalGain(0.5f);
        }
        layer.frequency = info.frequency;
        layer.weight = info.weight;
        layers.push_back(layer);
    }
    return layers;
}

inline std::vector<NoiseLayer>& getHeightNoise() {
    static std::vector<NoiseLayer> layers = loadNoiseLayers("NoiseInfo");
    return layers;
}

inline std::vector<NoiseLayer>& getMaskNoise() {
    static std::vector<NoiseLayer> layers = loadNoiseLayers("NoiseMask");
    return layers;
}

inline std::vector<NoiseLayer>& getMountainNoise() {
    static std::vector<NoiseLayer> layers = loadNoiseLayers("MountainNoise");
    return layers;
}

inline std::atomic<uint32_t>& terrainNoiseRevision() {
    static std::atomic<uint32_t> revision{0};
    return revision;
}

inline void reloadNoiseLayers() {
    getHeightNoise() = loadNoiseLayers("NoiseInfo");
    getMaskNoise() = loadNoiseLayers("NoiseMask");
    getMountainNoise() = loadNoiseLayers("MountainNoise");
    terrainNoiseRevision().fetch_add(1, std::memory_order_relaxed);
}

inline float sampleNoise(const std::vector<NoiseLayer>& layers,
                         float x, float z, int step = 1) {
    float value = 0.f;
    float totalWeight = 0.f;
    for (const NoiseLayer& layer : layers) {
        // Kleine Muster werden in groben LOD-Stufen ausgelassen, damit sie nicht flackern.
        if (layer.weight == 0.f || layer.frequency * static_cast<float>(step) > 0.5f)
            continue;
        value += layer.noise.GetNoise(x, z) * layer.weight;
        totalWeight += std::abs(layer.weight);
    }
    return totalWeight > 0.f ? value / totalWeight : 0.f;
}

inline float smoothstep(float low, float high, float value) {
    const float t = std::clamp((value - low) / (high - low), 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}

inline float islandDistance(const Island& island, float dx, float dz) {
    const float cosine = std::cos(island.angle);
    const float sine = std::sin(island.angle);
    const float localX = (dx * cosine + dz * sine) / island.shapeScaleX;
    const float localZ = (-dx * sine + dz * cosine) / island.shapeScaleZ;
    return std::sqrt(localX * localX + localZ * localZ);
}

// Ein einfacher, spitz zulaufender Bergkegel. Die Unterseiten-Spitzen und
// der Hauptgipfel verwenden dieselbe Grundform.
inline float pointedSpikeShape(float distance, float radius) {
    return std::clamp(1.f - distance / radius, 0.f, 1.f);
}

inline float islandEdgeNoise(const Island& island, float x, float z, int step) {
    const int maskStep = std::min(step, 32);
    const float broad = sampleNoise(getMaskNoise(),
                                    x + island.noiseOffsetX,
                                    z + island.noiseOffsetZ, maskStep);
    const float detail = sampleNoise(getMaskNoise(),
                                     x * 1.7f + island.noiseOffsetX + 71.f,
                                     z * 1.7f + island.noiseOffsetZ - 193.f, maskStep);
    return broad * island.edgeRoughness + detail * 4.f;
}

inline float pointedPeakShape(float distance, float radius, float sharpness) {
    const float normalized = distance / radius;
    const float broadMountain = std::exp(-sharpness * normalized * normalized);
    const float spire = std::pow(
        std::clamp(1.f - distance / (radius * 0.4f), 0.f, 1.f), 0.7f);
    // Der breite Kegel ist das Bergmassiv; die schmale Spitze macht den Gipfel spitz.
    return 0.72f * broadMountain + 0.28f * spire;
}

// Die Bergmaske erzeugt gebogene Kämme, die vom Inselzentrum nach außen laufen.
// Dazwischen bleiben breite, niedrigere Streifen als Täler und Wege frei.
inline float radialRidgeMask(const Island& island, float dx, float dz,
                             float x, float z, int step) {
    const int maskStep = std::min(step, 32);
    const float direction = std::atan2(dz, dx) - island.angle;
    const float bend = sampleNoise(getMaskNoise(),
                                   x + island.noiseOffsetX + 137.f,
                                   z + island.noiseOffsetZ - 251.f, maskStep);
    const float ridgePattern = 0.5f + 0.5f *
        std::cos(direction * static_cast<float>(island.ridgeCount) + bend * 1.7f);
    // Eine breite Schwelle macht überwiegend Hochland; die übrigen Streifen
    // werden später durch die Flussmasken zu Tälern eingeschnitten.
    return smoothstep(0.25f, 0.94f, ridgePattern);
}

inline Island islandAt(int cellX, int cellZ) {
    Island island;
    const uint32_t seed = hash(static_cast<uint32_t>(cellX),
                               static_cast<uint32_t>(cellZ), 44444u);

    // Die Insel am Ursprung bleibt mittig, damit dort ein fester Startpunkt liegt.
    const bool startIsland = cellX == 0 && cellZ == 0;
    island.isStartIsland = startIsland;
    // Jede Reihe wird anders verschoben und jede Insel leicht nachjustiert.
    // Hashes halten das Muster stabil, ohne die quadratischen Reihen sichtbar
    // aufeinander auszurichten.
    const float rowOffsetX = startIsland ? 0.f :
        (random01(hash(0u, static_cast<uint32_t>(cellZ), 1477u)) - 0.5f) *
            kIslandSpacing * 0.55f;
    const float jitterX = startIsland ? 0.f :
        (random01(seed) - 0.5f) * kIslandSpacing * 0.18f;
    const float jitterZ = startIsland ? 0.f :
        (random01(hash(cellX, cellZ, 9981u)) - 0.5f) * kIslandSpacing * 0.16f;
    island.x = static_cast<float>(cellX) * kIslandSpacing + rowOffsetX + jitterX;
    island.z = static_cast<float>(cellZ) * kIslandSpacing + jitterZ;
    island.radius = 180.f + random01(hash(cellX, cellZ, 7253u)) * 120.f;
    island.baseY = kIslandCenterHeight +
                   (random01(hash(cellX, cellZ, 3109u)) - 0.5f) *
                        2.f * kIslandHeightVariation;
    island.angle = random01(hash(cellX, cellZ, 4711u)) * 6.2831853f;
    island.spikeDepth = 24.f + island.radius * 0.17f;
    island.spikeCount = 3 + static_cast<int>((island.radius - 180.f) / 30.f);
    island.secondaryPeakCount = 1 + static_cast<int>(hash(cellX, cellZ, 6127u) & 1u);
    island.ridgeCount = 3 + static_cast<int>(random01(hash(cellX, cellZ, 8209u)) * 5.f);
    island.shapeScaleX = 0.88f + random01(hash(cellX, cellZ, 1823u)) * 0.22f;
    island.shapeScaleZ = 0.88f + random01(hash(cellX, cellZ, 2939u)) * 0.22f;
    island.noiseOffsetX = random01(hash(cellX, cellZ, 3947u)) * 10000.f;
    island.noiseOffsetZ = random01(hash(cellX, cellZ, 4051u)) * 10000.f;
    island.peakOffsetX = (random01(hash(cellX, cellZ, 5167u)) - 0.5f) *
                         island.radius * 0.10f;
    island.peakOffsetZ = (random01(hash(cellX, cellZ, 6271u)) - 0.5f) *
                         island.radius * 0.10f;
    island.peakHeight = 44.f + random01(hash(cellX, cellZ, 7381u)) * 10.f;
    island.secondaryPeakScale = 0.38f + random01(hash(cellX, cellZ, 7499u)) * 0.17f;
    island.secondaryPeakAngle = random01(hash(cellX, cellZ, 7603u)) * 6.2831853f;
    island.peakSharpness = 4.f + random01(hash(cellX, cellZ, 8491u)) * 1.5f;
    island.plateauHeight = 32.f + random01(hash(cellX, cellZ, 9511u)) * 10.f;
    island.rangeStart = 0.16f + random01(hash(cellX, cellZ, 3953u)) * 0.12f;
    island.plateauEnd = 0.94f + random01(hash(cellX, cellZ, 4067u)) * 0.04f;
    island.rangeHeight = 14.f + random01(hash(cellX, cellZ, 5171u)) * 13.f;
    island.valleyDepth = 28.f + random01(hash(cellX, cellZ, 6287u)) * 12.f;
    island.valleyWidth = 0.06f + random01(hash(cellX, cellZ, 5063u)) * 0.035f;
    island.edgeRoughness = 12.f + random01(hash(cellX, cellZ, 6173u)) * 10.f;

    // Die Startinsel bekommt einen mittigen Hauptgipfel und breite Täler.
    if (startIsland) {
        // CHUNK_HEIGHT ist 255. Der Gipfel bleibt darunter, damit er nicht
        // abgeschnitten wird und oben als künstliches Plateau endet.
        island.peakHeight = 65.f;
        island.peakSharpness = 6.5f;
        island.secondaryPeakCount = 2;
        island.secondaryPeakScale = 0.40f;
        island.peakOffsetX = 0.f;
        island.peakOffsetZ = 0.f;
        island.plateauHeight = 36.f;
        island.rangeStart = 0.30f;
        island.plateauEnd = 0.98f;
        island.rangeHeight = 18.f;
        island.valleyDepth = 28.f;
        island.valleyWidth = 0.10f;
    }
    return island;
}

inline float topHeightAt(const Island& island, float x, float z, int step = 1) {
    const float dx = x - island.x;
    const float dz = z - island.z;
    const float distance = islandDistance(island, dx, dz);
    const float edgeNoise = islandEdgeNoise(island, x, z, step);
    const float edgeDistance = island.radius - distance + edgeNoise;
    if (edgeDistance <= 0.f) return -1000.f;

    const float radial = distance / island.radius;
    const int maskStep = std::min(step, 32);
    const float boundaryWarp = sampleNoise(getMaskNoise(),
        x + island.noiseOffsetX + 509.f,
        z + island.noiseOffsetZ - 347.f, maskStep) * 0.055f;
    const float shapedRadial = radial + boundaryWarp;

    // Das hohe Gelände bedeckt die ganze Insel. Nur der zerklüftete Rand läuft
    // aus; so bleibt kein niedriges Vorland um ein kleines Himalaya-Gebiet.
    const float plateauMask = 1.f - smoothstep(
        island.plateauEnd, island.plateauEnd + 0.14f, shapedRadial);
    const float plateau = island.plateauHeight * plateauMask;

    // Die Hauptspitze ist deutlich höher und schärfer als das Hochland. Form
    // und Position ändern sich pro Insel, damit die Inseln eigene Silhouetten haben.
    const float peakDx = dx - island.peakOffsetX;
    const float peakDz = dz - island.peakOffsetZ;
    float peakDistance = islandDistance(island, peakDx, peakDz);
    if (island.isStartIsland) {
        // Die Maske verformt den Bergrücken ungleichmäßig, lässt den Gipfel
        // selbst aber nahe der Mitte.
        const float peakWarp = sampleNoise(getMaskNoise(),
            x * 0.55f + island.noiseOffsetX + 431.f,
            z * 0.55f + island.noiseOffsetZ - 719.f, std::min(step, 32));
        const float warpFade = smoothstep(0.f, island.radius * 0.08f, peakDistance);
        peakDistance = std::max(0.f,
            peakDistance + peakWarp * island.radius * 0.085f * warpFade);
    }
    float centralPeaks;
    if (island.isStartIsland) {
        // Zwei überlappende, weich auslaufende Formen bauen ein breites
        // Bergmassiv mit höherem Gipfel auf. So steht keine Kegelfläche auf
        // dem Himalaya-Hochland.
        const float bodyDistance = peakDistance / (island.radius * 0.46f);
        const float summitDistance = peakDistance / (island.radius * 0.22f);
        const float massif = 0.44f * island.peakHeight *
            std::exp(-2.f * bodyDistance * bodyDistance);
        const float summit = 0.56f * island.peakHeight *
            std::exp(-2.4f * summitDistance * summitDistance);
        const float peakNoise = sampleNoise(getMountainNoise(),
            x * 0.9f + island.noiseOffsetX + 619.f,
            z * 0.9f + island.noiseOffsetZ - 827.f, std::min(step, 16));
        const float mountainMask = std::clamp(
            1.f - peakDistance / (island.radius * 0.48f), 0.f, 1.f);
        // Ridged Noise bringt gebrochene Flanken und ungleiche Höhenlinien in
        // den Berg, statt einer sauberen, kreisförmigen Kontur.
        centralPeaks = massif + summit + peakNoise * 5.f * mountainMask;
    } else {
        const float mainPeakRadius = island.radius * 0.17f;
        const float mainPeakShape = pointedPeakShape(peakDistance, mainPeakRadius,
                                                     island.peakSharpness);
        centralPeaks = island.peakHeight * mainPeakShape;
    }
    for (int i = 0; i < island.secondaryPeakCount; ++i) {
        const float angle = island.angle + island.secondaryPeakAngle +
                            static_cast<float>(i) * 2.3999632f;
        const float offset = island.radius *
            (island.isStartIsland ? 0.19f : 0.14f) +
            island.radius * 0.045f * static_cast<float>(i);
        const float subPeakX = peakDx - std::cos(angle) * offset;
        const float subPeakZ = peakDz - std::sin(angle) * offset;
        const float subPeakDistance = islandDistance(island, subPeakX, subPeakZ);
        const float subPeakRadius = island.radius *
            ((island.isStartIsland ? 0.18f : 0.105f) +
             0.015f * static_cast<float>(i));
        const float subPeakShape = pointedPeakShape(
            subPeakDistance, subPeakRadius,
            island.isStartIsland ? 2.6f : island.peakSharpness * 1.1f);
        const float subPeakScale = island.secondaryPeakScale *
                                   (1.f - 0.12f * static_cast<float>(i));
        const float subPeakHeight =
            island.peakHeight * subPeakScale * subPeakShape;
        if (island.isStartIsland) {
            // Die Nebengipfel überlappen das Massiv als niedrigere Ausläufer.
            centralPeaks += 0.65f * subPeakHeight;
        } else {
            centralPeaks = std::max(centralPeaks, subPeakHeight);
        }
    }

    // Unterschiedlich viele, gebogene Kämme ziehen vom Zentralmassiv über das
    // Hochland. Ihre Reliefhöhe ist kleiner als die Fläche des Hochplateaus.
    const float rangeMask = smoothstep(island.rangeStart,
                                       island.rangeStart + 0.18f, radial) *
        (1.f - smoothstep(island.plateauEnd - 0.08f,
                          island.plateauEnd + 0.08f, shapedRadial));
    // Räumliches Ridge-Noise formt unregelmäßiges Hochland. Radiale Cosinus-
    // Kämme erzeugten gleichmäßige Speichen und wirken hier zu künstlich.
    const float ridgeTexture = sampleNoise(getMountainNoise(),
        x * 0.65f + island.noiseOffsetX + 311.f,
        z * 0.65f + island.noiseOffsetZ - 479.f, std::min(step, 16));
    const float ridgeVariation = 0.65f +
                                 0.70f * smoothstep(-1.f, 1.f, ridgeTexture);
    const float mountainRanges = island.rangeHeight * rangeMask * ridgeVariation;

    // Ein zweifach verzerrtes Noise-Feld macht mäandernde Täler. Sie
    // schneiden das Hochland ein, lassen aber deutlich mehr Hochfläche stehen.
    const int valleyStep = std::min(step, 32);
    const float warpAmount = island.radius * 0.12f;
    const float warpX = sampleNoise(getMaskNoise(),
        x * 0.4f + island.noiseOffsetX + 271.f,
        z * 0.4f + island.noiseOffsetZ + 91.f, valleyStep) * warpAmount;
    const float warpZ = sampleNoise(getMaskNoise(),
        x * 0.4f + island.noiseOffsetX - 153.f,
        z * 0.4f + island.noiseOffsetZ + 377.f, valleyStep) * warpAmount;
    const float riverField = sampleNoise(getMaskNoise(),
        x * 0.78f + island.noiseOffsetX + warpX,
        z * 0.78f + island.noiseOffsetZ + warpZ, valleyStep);
    const float riverMask = 1.f - smoothstep(island.valleyWidth,
                                              island.valleyWidth * 2.8f,
                                              std::abs(riverField));
    const float valleys = island.valleyDepth * riverMask * plateauMask *
                          smoothstep(0.12f, 0.30f, radial);

    // Außerhalb des Gebirges bekommt die Insel noch eine zweite, weichere
    // Noise-Schicht. So bleiben breite hügelige Flächen bis zum Rand erhalten.
    const float outerLandMask = smoothstep(island.plateauEnd - 0.06f,
                                           island.plateauEnd + 0.12f, shapedRadial);
    const float outerHills = sampleNoise(getHeightNoise(),
                                         x * 0.65f + island.noiseOffsetX,
                                         z * 0.65f + island.noiseOffsetZ,
                                         std::min(step, 8)) *
                             kOuterHillsHeight * outerLandMask;
    const float hills = sampleNoise(getHeightNoise(),
                                    x + island.noiseOffsetX * 0.2f,
                                    z + island.noiseOffsetZ * 0.2f,
                                    std::min(step, 8)) * kHillsHeight;
    const float terrainHeight = island.baseY + hills + plateau + mountainRanges +
                                centralPeaks + outerHills - valleys;
    return terrainHeight;
}

inline float bottomHeightAt(const Island& island, float x, float z,
                            float topY, int step) {
    const float dx = x - island.x;
    const float dz = z - island.z;
    const float distance = islandDistance(island, dx, dz);
    const float inside = std::clamp(1.f - distance / island.radius, 0.f, 1.f);

    // Dünne Ränder werden dicker zur Mitte. Zusätzliche Kegel bilden die Spitzen.
    const float bottomBase = topY - (kCliffHeight + 38.f * inside);
    const float radial = distance / island.radius;
    const float rootBand = smoothstep(0.10f, 0.30f, radial) *
                           (1.f - smoothstep(0.76f, 0.94f, radial));
    const float rootRidges = kUnderRootHeight * rootBand *
                             radialRidgeMask(island, dx, dz, x, z, step);
    const float undersideNoise = sampleNoise(getMountainNoise(),
        x * 1.4f + island.noiseOffsetX + 701.f,
        z * 1.4f + island.noiseOffsetZ - 239.f, std::min(step, 16));
    const float tornRock = 14.f * inside * smoothstep(0.25f, 0.9f, undersideNoise);

    float deepestSpike = 0.f;
    const float spikeWidth = 6.2831853f / static_cast<float>(island.spikeCount);
    for (int i = 0; i < island.spikeCount; ++i) {
        const float variation = 0.5f + 0.5f *
            std::sin(static_cast<float>(i) * 2.3999632f + island.angle * 1.7f);
        const float angle = island.angle + spikeWidth * static_cast<float>(i) +
                            (variation - 0.5f) * 0.48f;
        const float ringRadius = island.radius * (0.30f + 0.12f * variation);
        const float spikeRadius = island.radius * (0.16f + 0.08f * variation);
        const float spikeDepth = island.spikeDepth * (0.72f + 0.48f * variation);
        const float spikeX = island.x + std::cos(angle) * ringRadius;
        const float spikeZ = island.z + std::sin(angle) * ringRadius;
        const float sx = x - spikeX;
        const float sz = z - spikeZ;
        const float spikeDistance = std::sqrt(sx * sx + sz * sz);
        const float spike = spikeDepth * pointedSpikeShape(spikeDistance, spikeRadius);
        deepestSpike = std::max(deepestSpike, spike);
    }
    // Kämme, Risse und ungleichmäßige Spitzen lassen die Unterseite wie
    // herausgerissenes, zerklüftetes Gebirge aussehen.
    return std::max(2.f, bottomBase - deepestSpike - rootRidges - tornRock);
}

// Ober- und Unterseite ändern sich nicht mit y. Pro Worker behalten wir
// deshalb die letzten Spaltenwerte in einem kleinen, festen Cache.
inline const TerrainColumn& terrainColumnAt(float x, float z, int step) {
    constexpr std::size_t cacheSize = 64;
    static thread_local std::array<TerrainColumn, cacheSize> cache{};
    static thread_local std::size_t nextCacheSlot = 0;
    const uint32_t revision =
        terrainNoiseRevision().load(std::memory_order_relaxed);

    for (const TerrainColumn& column : cache) {
        if (column.valid && column.x == x && column.z == z &&
            column.step == step && column.noiseRevision == revision)
            return column;
    }

    TerrainColumn& column = cache[nextCacheSlot++ % cacheSize];
    column = TerrainColumn{};
    column.x = x;
    column.z = z;
    column.step = step;
    column.noiseRevision = revision;
    column.valid = true;

    const int cellX = static_cast<int>(std::floor(x / kIslandSpacing));
    const int cellZ = static_cast<int>(std::floor(z / kIslandSpacing));
    int islandIndex = 0;
    for (int offsetZ = -1; offsetZ <= 1; ++offsetZ) {
        for (int offsetX = -1; offsetX <= 1; ++offsetX) {
            const Island island = islandAt(cellX + offsetX, cellZ + offsetZ);
            IslandColumn& surface = column.islands[islandIndex++];
            const float dx = x - island.x;
            const float dz = z - island.z;
            const float distance = islandDistance(island, dx, dz);
            if (distance > kLargestIsland + 10.f) continue;

            surface.topY = topHeightAt(island, x, z, step);
            if (surface.topY < -900.f) continue;

            surface.edgeDistance =
                island.radius - distance + islandEdgeNoise(island, x, z, step);
            surface.bottomY = bottomHeightAt(island, x, z, surface.topY, step);
            // Density ist positiv nur zwischen diesen beiden ganzzahligen
            // Blockpositionen (die Oberkante selbst gehört nicht mehr dazu).
            surface.topBlockY = static_cast<int>(std::ceil(surface.topY)) - 1;
            surface.bottomBlockY = static_cast<int>(std::floor(surface.bottomY)) + 1;
            surface.valid = true;
        }
    }
    return column;
}

inline Sample sampleDensityAt(float x, float y, float z, int step) {
    Sample sample;
    // Nächstgelegene Insel getrennt von der Dichte merken: die Dichte bleibt bei
    // -1 gedeckelt, die Blockhöhen gibt es trotzdem auch weit in der Luft.
    float best = -1.0e9f;
    const TerrainColumn& column = terrainColumnAt(x, z, step);
    for (const IslandColumn& surface : column.islands) {
        if (!surface.valid) continue;
        const float candidate = std::min({
            surface.edgeDistance,
            surface.topY - y,
            y - surface.bottomY
        });
        if (candidate > best) {
            best = candidate;
            sample.density = std::max(candidate, -1.f);
            sample.topBlockY = surface.topBlockY;
            sample.bottomBlockY = surface.bottomBlockY;
        }
    }
    return sample;
}

inline float densityAt(float x, float y, float z, int step = 1) {
    return sampleDensityAt(x, y, z, step).density;
}

inline Sample sampleAt(int wx, int wy, int wz, int step) {
    return sampleDensityAt(static_cast<float>(wx), static_cast<float>(wy),
                           static_cast<float>(wz), step);
}

inline int groundSurfaceY(int wx, int wz) {
    const int cellX = static_cast<int>(std::floor(static_cast<float>(wx) / kIslandSpacing));
    const int cellZ = static_cast<int>(std::floor(static_cast<float>(wz) / kIslandSpacing));
    float top = -1000.f;
    for (int offsetZ = -1; offsetZ <= 1; ++offsetZ) {
        for (int offsetX = -1; offsetX <= 1; ++offsetX) {
            const Island island = islandAt(cellX + offsetX, cellZ + offsetZ);
            const float height = topHeightAt(island, static_cast<float>(wx),
                                             static_cast<float>(wz));
            top = std::max(top, height);
        }
    }
    return top > -900.f ? static_cast<int>(std::ceil(top)) : 0;
}

} // namespace greenFlora
