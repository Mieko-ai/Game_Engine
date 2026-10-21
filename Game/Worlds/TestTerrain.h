//
// Terrain der Testwelt (flecsSystemTest): exakt wiederholende Kachel aus
// schwebenden Inseln, spitzen Türmen und Bergen.
//
// Bewusst OHNE Engine-Abhängigkeiten (kein Chunk.h/BlockLib.h/GL): sampleAt()
// liefert Dichte + abstraktes Material, die Welt mappt das auf BlockIds. Damit
// ist die Generierung standalone kompilier- und prüfbar — die Zahlenwerte unten
// (Höhenbudget, Insel-Schwelle) sind Tuning und wollen nachgemessen werden.
//
// Alles pur und ohne State → erfüllt den TerrainDensityFn-Kontrakt aus
// TerrainSource.h (paralleler Aufruf aus mehreren Loader-Worker-Threads).
//

#pragma once
#include "TileableNoise.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace testterrain {

// Weltperiode in Blöcken: das Terrain wiederholt sich exakt alle kTile Blöcke auf
// X und Z. 4096 = 256 Chunks → ~3,5 Wiederholungen bis zur Renderdistanz (448
// Chunks, game.json). Muss NICHT zur Chunkgröße passen — die Kachelung sitzt im
// Noise-Gitter, nicht im Chunk-Raster.
constexpr float kTile = 4096.f;

// ── Höhenbudget ─────────────────────────────────────────────────────────────
// CHUNK_HEIGHT (128) ist die harte Decke. Die Maxima unten sind Einzel-Maxima und
// addieren sich theoretisch auf ~141 — dagegen steht die weiche Decke in
// groundHeight(), nicht ein knappes Budget: ein Turm DARF auf einem Berg stehen.
constexpr float kBaseLow     = 16.f; // Talsohle
constexpr float kBaseRange   = 12.f; // Hügeligkeit der Grundfläche
constexpr float kMountainMax = 50.f;
constexpr float kTowerMax    = 60.f;
constexpr float kDetailMax   = 3.f;

// Weiche Decke: ab kSoftTop werden Gipfel gestaucht und nähern sich kHardTop
// asymptotisch, statt bei CHUNK_HEIGHT hart abgeschnitten zu werden — ein min()
// gäbe flache Plateaus genau dort, wo die Spitzen sein sollen.
constexpr float kSoftTop = 96.f;
constexpr float kHardTop = 124.f;

constexpr float kIslandCenterY = 110.f;
constexpr float kIslandHalfY   = 14.f;
// Schwelle auf dem Inselfeld: höher = weniger und kleinere Inseln, mehr Himmel.
// Der einzige Regler für die Insel-Dichte.
constexpr float kIslandThreshold = 0.42f;
constexpr int   kIslandCells     = 18; // Wellenlänge 4096/18 ≈ 228 Blöcke

// ── Materialregeln ──────────────────────────────────────────────────────────
// Hangneigung (Höhendifferenz pro Block), ab der die Oberfläche Fels statt Gras
// bekommt. Ohne diesen Test bekommt JEDE Spalte ihren obersten Block als Gras —
// auch senkrechte Turmflanken und Klippen. Das ist der klassische Heightmap-
// Fehler und der Grund, warum Gras sonst an Wänden klebt.
// Wert aus der gemessenen Hangverteilung: p50 0,12 / p90 0,42 / p99 1,29 →
// 0,5 macht ~8 % der Fläche zu Fels, also genau die echten Steilstellen.
constexpr float kCliffSlope = 0.5f;

// Höhe, ab der die Oberfläche kahl wird (Gipfel/Türme tragen kein Gras).
// Gemessene Höhenverteilung: p50 33 / p90 50 / p99 68 → 54 trifft die oberen
// ~7 %. kRockJitter verrauscht die Grenze, sonst zöge sie sich als exakte
// Höhenlinie durch die Landschaft.
constexpr float kRockLine   = 54.f;
constexpr float kRockJitter = 12.f;

constexpr uint32_t kSeedBase   = 1337111;
constexpr uint32_t kSeedMask   = 90210;
constexpr uint32_t kSeedMount  = 33333;
constexpr uint32_t kSeedTowerA = 4711;
constexpr uint32_t kSeedTowerB = 8123;
constexpr uint32_t kSeedDetail = 22222;
constexpr uint32_t kSeedIsland = 44444;
constexpr uint32_t kSeedCave   = 55555;
constexpr uint32_t kSeedRock   = 60613;

enum class Material { Stone, Dirt, Grass };

struct Sample {
    float    density  = -1.f;            // > 0 = solide
    Material material = Material::Stone; // nur gültig, wenn density > 0
};

inline float smoothstepf(float e0, float e1, float x) {
    const float t = std::min(1.f, std::max(0.f, (x - e0) / (e1 - e0)));
    return t * t * (3.f - 2.f * t);
}

// Bodenhöhe der Spalte (wx, wz) — reine Heightmap, bewusst ohne Überhänge: das
// Fernband kann nur Spalten darstellen (ColumnSample in TerrainSource.h),
// Überhänge im Boden würden dort zu Säulen kollabieren.
//
// thread_local-Cache davor: die Engine fragt dieselbe Säule vielfach hintereinander
// ab (Lattice-Fill: alle 33 y-Ebenen einer Gitter-Säule; densityColumn: Grob-Scan +
// Binärsuche ≈ 14 Samples derselben Spalte; Slope-Test: ±2-Nachbarn, die kurz darauf
// selbst Zentren sind). Ein Direct-Mapped-Cache macht aus ~15 Noise-Evals pro
// Aufruf im Schnitt ~1 pro SÄULE. Deterministisch und pro Thread eigener Speicher
// → der pur/parallel-Kontrakt von TerrainDensityFn bleibt erfüllt.
namespace detail {
struct GroundCache {
    static constexpr uint32_t kSlots = 2048; // 2^n; 24 KB je Worker-Thread
    uint64_t key[kSlots];
    float    val[kSlots];
    GroundCache() { std::memset(key, 0xFF, sizeof(key)); } // ~0 = frei (wäre NaN/NaN)
};
} // namespace detail

float groundHeightUncached(float wx, float wz);

inline float groundHeight(float wx, float wz) {
    thread_local detail::GroundCache cache;
    uint32_t bx, bz;
    std::memcpy(&bx, &wx, 4);
    std::memcpy(&bz, &wz, 4);
    const uint64_t k = (static_cast<uint64_t>(bx) << 32) | bz;
    uint64_t h = k * 0x9E3779B97F4A7C15ull;
    h ^= h >> 32;
    const uint32_t slot = static_cast<uint32_t>(h) & (detail::GroundCache::kSlots - 1);
    if (cache.key[slot] == k) return cache.val[slot];
    const float v = groundHeightUncached(wx, wz);
    cache.key[slot] = k;
    cache.val[slot] = v;
    return v;
}

// Oberkante derselben Bodenquelle, aus der sampleAt() die Nah- und Fernflächen
// ableitet. Objekt- und Spieler-Spawns können so exakt auf dem Terrain sitzen.
inline int groundSurfaceY(int wx, int wz) {
    return static_cast<int>(std::ceil(groundHeight(static_cast<float>(wx),
                                                   static_cast<float>(wz))));
}

inline float groundHeightUncached(float wx, float wz) {
    const float u = wx / kTile;
    const float v = wz / kTile;

    // Grundfläche: weite, flache Wellen (Wellenlänge ~2048 Blöcke).
    const float base = tnoise::fbm2(u, v, 2, 3, kSeedBase) * 0.5f + 0.5f;
    float h = kBaseLow + base * kBaseRange;

    // Gebirgs-Maske: ridged-Noise liegt sonst flächendeckend an und es gäbe gar
    // keine Ebenen. Die Berge sollen Regionen sein, keine Grundtextur. Die Kanten
    // sind an der GEMESSENEN Verteilung von fbm2(3,2) gesetzt (roh nur ±0,6, nach
    // *0,5+0,5 also p10 0,37 / p50 0,50 / p90 0,63) — mit weiter außen liegenden
    // Kanten schneidet die Maske praktisch alle Berge weg.
    const float maskRaw = tnoise::fbm2(u, v, 3, 2, kSeedMask) * 0.5f + 0.5f;
    const float mask    = smoothstepf(0.42f, 0.60f, maskRaw);

    // Berge: ridged fBm, quadriert. Roh liegt der Mittelwert bei 0,59 — die Kämme
    // wären damit eher Hochebene als Relief; das Quadrat drückt die Senken herunter
    // und lässt die Grate stehen.
    const float m = tnoise::fbm2(u, v, 4, 4, kSeedMount, /*ridged*/ true);
    h += m * m * mask * kMountainMax;

    // Türme: Produkt zweier UNABHÄNGIGER Grat-Felder. Ein einzelnes ridged-Feld
    // ergibt lange Mauern; das Produkt wird nur dort groß, wo sich zwei Grate
    // kreuzen → isolierte Spitzen. ^3 zieht Flanken steil und Basis schmal
    // (gemessen: p50 0,04, p99 0,54 → hohe Türme bleiben selten).
    const float ta = tnoise::fbm2(u, v, 12, 2, kSeedTowerA, /*ridged*/ true);
    const float tb = tnoise::fbm2(u, v, 12, 2, kSeedTowerB, /*ridged*/ true);
    const float tw = ta * tb;
    h += tw * tw * tw * kTowerMax;

    // Feindetail: Wellenlänge 4096/64 = 64 Blöcke. Bleibt auch beim gröbsten
    // Fern-step (16) mit 4 Samples/Welle über Nyquist → darf in JEDER Stufe
    // mitlaufen, ohne dass Nah- und Fernband auseinanderlaufen.
    h += tnoise::fbm2(u, v, 64, 2, kSeedDetail) * kDetailMax;

    // Weiche Decke (siehe kSoftTop): asymptotisch gegen kHardTop, nie darüber.
    if (h > kSoftTop) {
        const float over = h - kSoftTop;
        const float room = kHardTop - kSoftTop;
        h = kSoftTop + room * (1.f - std::exp(-over / room));
    }

    return h;
}

// Rohes Inselfeld: > 0 = solide. Linsenförmige Hülle um kIslandCenterY — das Feld
// verschwindet an den Bandrändern, damit keine Insel an der Chunk-Decke
// abgeschnitten wird. Wird für die Materialwahl ein zweites Mal knapp darüber
// ausgewertet (Oberseiten-Test), deshalb eine eigene Funktion.
inline float islandField(float wx, float wy, float wz) {
    const float env = 1.f - std::fabs(wy - kIslandCenterY) / kIslandHalfY;
    if (env <= 0.f) return -1.f;
    // y gestreckt (×6): über die 28 Blöcke Bandhöhe würde das Noise sonst kaum
    // variieren und die Inseln wären reine Prismen statt Linsen.
    const float n = tnoise::fbm3(wx / kTile, wy * 6.f / kTile, wz / kTile,
                                 kIslandCells, 3, kSeedIsland);
    return (n + 0.30f) * env - kIslandThreshold;
}

// step = Abtastschrittweite in Blöcken (siehe TerrainDensityFn-Kontrakt).
inline Sample sampleAt(int wx, int wy, int wz, int step) {
    const float x = static_cast<float>(wx);
    const float y = static_cast<float>(wy);
    const float z = static_cast<float>(wz);

    // ── Boden ───────────────────────────────────────────────────────────────
    const float height  = groundHeight(x, z);
    float       groundD = height - y;

    // Höhlen nur im Nahband: Wellenlänge ~43 Blöcke — bei grobem step würde die
    // Abtastung sie zu Löchern in der Oberfläche aliasen (Nahtlöcher an den
    // LOD-Grenzen). TerrainSource.h erlaubt genau dieses Band-Limiting.
    if (step <= 2 && groundD > 5.f && y < height - 4.f) {
        constexpr int   kCaveCells = 96; // Wellenlänge 4096/96 ≈ 43 Blöcke
        constexpr float s          = static_cast<float>(kCaveCells) / kTile;
        if (tnoise::noise3(x * s, y * s, z * s, kCaveCells, kSeedCave) > 0.55f)
            groundD = -1.f;
    }

    // ── Schwebende Inseln (echte 3D-Dichte) ─────────────────────────────────
    // Vereinigung mit dem Boden per max. ×20 skaliert das Feld grob auf Blöcke,
    // damit die Dichte-Interpolation in densityFillBlocks eine ähnliche Steigung
    // sieht wie beim Boden (dort exakt 1 pro Block).
    const float islandD  = islandField(x, y, z) * 20.f;
    const bool  isIsland = islandD > groundD;

    Sample out;
    out.density = isIsland ? islandD : groundD;
    if (out.density <= 0.f) return out;

    // ── Material ────────────────────────────────────────────────────────────
    if (isIsland) {
        // Die Linse hat zwei Feldgrenzen: "Luft darüber" allein macht auch ihre
        // UNTERSEITE zu Gras. Also zusätzlich Substanz darunter verlangen — und
        // am hauchdünnen Rand (Luft oben UND unten, ein Voxel dick) Fels setzen,
        // sonst schwebt dort eine Grasnarbe ohne Insel darunter.
        const bool airAbove   = islandField(x, y + 1.f, z) <= 0.f;
        const bool solidBelow = islandField(x, y - 1.f, z) > 0.f;
        if (airAbove)
            out.material = solidBelow ? Material::Grass : Material::Stone;
        else if (islandField(x, y + 3.f, z) <= 0.f)
            out.material = Material::Dirt;
        else
            out.material = Material::Stone;
        return out;
    }

    if (groundD >= 6.f) {
        out.material = Material::Stone; // Tiefe: ohnehin Fels, kein Hang-Sample nötig
        return out;
    }

    // Hangneigung nur an der Oberfläche auswerten (4 zusätzliche Höhen-Samples).
    constexpr float e  = 2.f;
    const float     dx = groundHeight(x + e, z) - groundHeight(x - e, z);
    const float     dz = groundHeight(x, z + e) - groundHeight(x, z - e);
    const float slope  = std::max(std::fabs(dx), std::fabs(dz)) / (2.f * e);

    // Kahler Fels an Steilstellen ODER in Höhenlage — Klippen, Turmflanken und
    // Gipfel. Der Rest bekommt das Gras/Erde-Profil.
    const float jitter = tnoise::fbm2(x / kTile, z / kTile, 24, 2, kSeedRock) * kRockJitter;
    if (slope > kCliffSlope || height + jitter > kRockLine) {
        out.material = Material::Stone;
        return out;
    }

    // Genau EIN Grasvoxel: der oberste solide Voxel einer Spalte hat
    // groundD = height - floor(height) und liegt damit immer in [0, 1).
    out.material = (groundD < 1.0f) ? Material::Grass : Material::Dirt;
    return out;
}

} // namespace testterrain
