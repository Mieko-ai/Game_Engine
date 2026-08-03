//
// Exakt kachelbares Gradient-Noise (Perlin) für Welten mit wiederholendem Terrain.
//
// Warum nicht FastNoiseLite: OpenSimplex2 ist nicht periodisch, und FastNoiseLite
// bietet nur 2D/3D — der übliche Kachel-Trick (4D-Noise auf einem Torus) ist damit
// nicht möglich. Der 2D-Ersatztrick (vier Samples an den Kachelecken bilinear
// überblenden) kachelt zwar, mittelt in der Kachelmitte aber vier unabhängige
// Noise-Werte: die Amplitude halbiert sich dort, jede Kachel bekäme eine sichtbare
// flache Delle in der Mitte. Hier wrappt stattdessen das Gitter selbst — der Hash
// der Gitterzelle rechnet modulo der Periode. Wiederholung exakt, Amplitude überall
// gleich.
//
// Alle Funktionen sind pur und ohne State → erfüllen den TerrainDensityFn-Kontrakt
// (paralleler Aufruf aus mehreren Loader-Worker-Threads und dem Update-Thread).
//
// Kachel-Konvention: u/v sind KACHEL-Koordinaten, nicht Weltkoordinaten. u = 1.0
// ist genau eine Wiederholung. `cells` = Gitterzellen der ersten Oktave über die
// Kachel; jede weitere Oktave verdoppelt sie. Weil cells ganzzahlig bleibt, wrappt
// jede Oktave bei u = 1 — und damit auch ihre Summe.
//

#pragma once
#include <cmath>
#include <cstdint>

namespace tnoise {

inline uint32_t hashCell(uint32_t x, uint32_t y, uint32_t z, uint32_t seed) {
    uint32_t h = seed * 0x9E3779B1u;
    h ^= x * 0x85EBCA6Bu;
    h ^= y * 0xC2B2AE35u;
    h ^= z * 0x27D4EB2Fu;
    h ^= h >> 15; h *= 0x2C1B3C6Du;
    h ^= h >> 12; h *= 0x297A2D39u;
    h ^= h >> 15;
    return h;
}

// Positiver Modulo — der eingebaute % liefert bei negativen Weltkoordinaten
// negative Reste und würde die Kachel an x < 0 zerreißen.
inline int wrapi(int v, int period) {
    const int m = v % period;
    return m < 0 ? m + period : m;
}

inline float fade(float t)                      { return t * t * t * (t * (t * 6.f - 15.f) + 10.f); }
inline float lerpf(float a, float b, float t)   { return a + (b - a) * t; }

// 8 gleichverteilte Einheits-Gradienten (45°-Schritte).
inline float grad2(uint32_t h, float x, float y) {
    constexpr float k = 0.70710678f;
    constexpr float gx[8] = { 1.f,  k, 0.f,  -k, -1.f,  -k, 0.f,  k };
    constexpr float gy[8] = { 0.f,  k, 1.f,   k, 0.f,   -k, -1.f, -k };
    const uint32_t i = h & 7u;
    return gx[i] * x + gy[i] * y;
}

// 12 Kanten-Gradienten des Würfels, auf Einheitslänge normiert (klassisches Perlin-3D).
inline float grad3(uint32_t h, float x, float y, float z) {
    constexpr float k = 0.70710678f;
    constexpr float g[12][3] = {
        { k,  k, 0.f}, {-k,  k, 0.f}, { k, -k, 0.f}, {-k, -k, 0.f},
        { k, 0.f,  k}, {-k, 0.f,  k}, { k, 0.f, -k}, {-k, 0.f, -k},
        {0.f,  k,  k}, {0.f, -k,  k}, {0.f,  k, -k}, {0.f, -k, -k},
    };
    const float* v = g[h % 12u];
    return v[0] * x + v[1] * y + v[2] * z;
}

// Periodisches 2D-Perlin: noise2(x + period, z) == noise2(x, z), exakt.
// x/z sind Gitterkoordinaten (nicht Welt-Blöcke). Ergebnis ~[-1, 1].
inline float noise2(float x, float z, int period, uint32_t seed) {
    const int   xi = static_cast<int>(std::floor(x));
    const int   zi = static_cast<int>(std::floor(z));
    const float fx = x - static_cast<float>(xi);
    const float fz = z - static_cast<float>(zi);

    const uint32_t x0 = static_cast<uint32_t>(wrapi(xi,     period));
    const uint32_t x1 = static_cast<uint32_t>(wrapi(xi + 1, period));
    const uint32_t z0 = static_cast<uint32_t>(wrapi(zi,     period));
    const uint32_t z1 = static_cast<uint32_t>(wrapi(zi + 1, period));

    const float n00 = grad2(hashCell(x0, z0, 0u, seed), fx,       fz);
    const float n10 = grad2(hashCell(x1, z0, 0u, seed), fx - 1.f, fz);
    const float n01 = grad2(hashCell(x0, z1, 0u, seed), fx,       fz - 1.f);
    const float n11 = grad2(hashCell(x1, z1, 0u, seed), fx - 1.f, fz - 1.f);

    const float u = fade(fx), v = fade(fz);
    // √2: Perlin-2D mit Einheitsgradienten reicht nur bis ±0,707.
    return 1.41421356f * lerpf(lerpf(n00, n10, u), lerpf(n01, n11, u), v);
}

// Periodisches 3D-Perlin — periodisch in x/z, FREI in y: die Welt kachelt
// horizontal, vertikal gibt es nichts zu wiederholen. Ergebnis ~[-1, 1].
inline float noise3(float x, float y, float z, int period, uint32_t seed) {
    const int   xi = static_cast<int>(std::floor(x));
    const int   yi = static_cast<int>(std::floor(y));
    const int   zi = static_cast<int>(std::floor(z));
    const float fx = x - static_cast<float>(xi);
    const float fy = y - static_cast<float>(yi);
    const float fz = z - static_cast<float>(zi);

    const uint32_t x0 = static_cast<uint32_t>(wrapi(xi,     period));
    const uint32_t x1 = static_cast<uint32_t>(wrapi(xi + 1, period));
    const uint32_t z0 = static_cast<uint32_t>(wrapi(zi,     period));
    const uint32_t z1 = static_cast<uint32_t>(wrapi(zi + 1, period));
    const uint32_t y0 = static_cast<uint32_t>(yi);
    const uint32_t y1 = static_cast<uint32_t>(yi + 1);

    const float n000 = grad3(hashCell(x0, y0, z0, seed), fx,       fy,       fz);
    const float n100 = grad3(hashCell(x1, y0, z0, seed), fx - 1.f, fy,       fz);
    const float n010 = grad3(hashCell(x0, y1, z0, seed), fx,       fy - 1.f, fz);
    const float n110 = grad3(hashCell(x1, y1, z0, seed), fx - 1.f, fy - 1.f, fz);
    const float n001 = grad3(hashCell(x0, y0, z1, seed), fx,       fy,       fz - 1.f);
    const float n101 = grad3(hashCell(x1, y0, z1, seed), fx - 1.f, fy,       fz - 1.f);
    const float n011 = grad3(hashCell(x0, y1, z1, seed), fx,       fy - 1.f, fz - 1.f);
    const float n111 = grad3(hashCell(x1, y1, z1, seed), fx - 1.f, fy - 1.f, fz - 1.f);

    const float u = fade(fx), v = fade(fy), w = fade(fz);
    const float a = lerpf(lerpf(lerpf(n000, n100, u), lerpf(n010, n110, u), v),
                          lerpf(lerpf(n001, n101, u), lerpf(n011, n111, u), v), w);
    return 1.15470054f * a; // ±0,866 → ±1
}

// fBm über `octaves` Oktaven (Lacunarity 2, Gain 0,5).
// ridged = true: pro Oktave 1-|n| quadriert → Grate statt Kuppen, Ergebnis [0, 1].
// ridged = false: Ergebnis ~[-1, 1] (in der Praxis selten über ±0,7).
inline float fbm2(float u, float v, int cells, int octaves, uint32_t seed, bool ridged = false) {
    float sum = 0.f, amp = 1.f, norm = 0.f;
    int   c   = cells;
    for (int i = 0; i < octaves; ++i) {
        float n = noise2(u * static_cast<float>(c), v * static_cast<float>(c), c, seed + i * 1013u);
        if (ridged) { n = 1.f - std::fabs(n); n *= n; }
        sum  += amp * n;
        norm += amp;
        amp  *= 0.5f;
        c    *= 2;
    }
    return sum / norm;
}

// fBm in 3D. u/w kacheln, v ist die freie Vertikale (siehe noise3).
inline float fbm3(float u, float v, float w, int cells, int octaves, uint32_t seed) {
    float sum = 0.f, amp = 1.f, norm = 0.f;
    int   c   = cells;
    for (int i = 0; i < octaves; ++i) {
        sum  += amp * noise3(u * static_cast<float>(c), v * static_cast<float>(c),
                             w * static_cast<float>(c), c, seed + i * 1013u);
        norm += amp;
        amp  *= 0.5f;
        c    *= 2;
    }
    return sum / norm;
}

} // namespace tnoise
