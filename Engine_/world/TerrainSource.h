#pragma once
#include <functional>

#include "Chunk.h" // BlockId, CHUNK_HEIGHT

// Spaltenbasierte Terrain-Quelle für das Fernband (Phase 2 der Multi-km-Roadmap).
//
// Eine Welt beschreibt ihr Terrain als reine Funktion Weltspalte → ColumnSample.
// Daraus leitet WorldBase::setTerrain() BEIDE Erzeuger ab:
//  - Nahband: fillChunkFromColumns füllt echte Voxel-Chunks (Edits, Kollision, greedy).
//  - Fernband: ChunkMesher::buildFar meshed direkt aus den Samples — ohne Chunk,
//    ohne 32-KB-blocks-Array. Nah und fern stimmen damit per Konstruktion überein.
//
// Die Funktion MUSS pur/deterministisch sein: Worker-Threads rufen sie parallel auf
// (FastNoiseLite::GetNoise ist const → eine per-value gecapturte Instanz ist safe).
struct ColumnSample {
    int     height = 0; // solide Blöcke bei y in [0, height); 0 = leere Spalte; > CHUNK_HEIGHT wird geklemmt
    BlockId top    = 0; // Oberflächenblock (y = height-1) → Top-Face-Textur/-Farbe
    BlockId side   = 0; // Flankenblock für Skirts/Untergrund (0 = top verwenden)
};

using TerrainColumnFn = std::function<ColumnSample(int wx, int wz)>;

// ── Vereinheitlichte 3D-Dichte-Quelle (Density-Pyramide) ────────────────────
//
// Eine Welt beschreibt ihr Terrain als reine Funktion Weltposition → Dichte.
// Nahband-Voxel (WorldBase::fillChunkFromDensity) und Fernband-Meshes
// (ChunkMesher::buildFar/buildFarRegion via densityColumn) werden BEIDE daraus
// erzeugt — eine Quelle, alle Detailstufen.
struct DensitySample {
    float   density   = -1.f; // > 0 = solide, <= 0 = Luft
    BlockId blockHint = 0;    // Blocktyp, falls solide
};

// step = Abtastschrittweite in Blöcken (1 = voll aufgelöst). Die Welt DARF damit
// Band-Limiting machen: Features, die feiner als 2*step sind (hohe Noise-Oktaven,
// Höhlen-Carving), bei grobem step weglassen — sonst aliast die Abtastung
// (Flackern, Löcher an LOD-Nähten). Grobe Abtaster verlassen sich darauf, dass
// die Oberfläche bei großem step nicht von schmalen Hohlräumen durchbrochen wird.
//
// Kontrakt wie bei TerrainColumnFn: pur/deterministisch, wird von mehreren
// Loader-Worker-Threads UND dem Update-Thread parallel aufgerufen (eine
// per-value gecapturte FastNoiseLite-Instanz ist safe, GetNoise ist const).
// wy kann 0..CHUNK_HEIGHT einschließlich sein (Gitter-Abschlussebene).
using TerrainDensityFn = std::function<DensitySample(int wx, int wy, int wz, int step)>;

// Leitet die Spalten-Sicht aus der Dichte ab (Fernband-Adapter): scannt von oben
// in stepY-Schritten abwärts bis zum ersten soliden Sample. Die Höhe ist KONSERVATIV
// die zuletzt gesehene Luft-Ebene (echte Oberfläche liegt in [y_s+1, prevAir]) —
// nie niedriger als die echte Oberfläche, damit die Naht Fernband über Nahband
// garantiert bleibt (Fern-Zellen dürfen überstehen, nie Löcher reißen).
// Bei stepY = 1 exakt der klassische Spalten-Scan (height = y_s + 1).
// top = blockHint am Fund-Sample (kann bei grobem stepY ein Untergrund-Block sein —
// Welten, die das stört, machen blockHint step-aware: height - wy <= step → Oberfläche),
// side = blockHint ein stepY tiefer.
inline ColumnSample densityColumn(const TerrainDensityFn& fn, int wx, int wz, int stepY) {
    int prevAir = CHUNK_HEIGHT; // letztes als Luft gesehenes y (exklusive Obergrenze)
    for (int y = CHUNK_HEIGHT - 1; y >= 0; y -= stepY) {
        const DensitySample s = fn(wx, y, wz, stepY);
        if (s.density > 0.f) {
            ColumnSample out;
            out.height = prevAir;
            out.top    = s.blockHint;
            const int ySide = y - stepY;
            out.side = ySide >= 0 ? fn(wx, ySide, wz, stepY).blockHint : s.blockHint;
            return out;
        }
        prevAir = y;
    }
    // Tail: der Scan endet bei y = stepY-1 — Boden-Spalten unterhalb des tiefsten
    // Gitterpunkts nicht verpassen (ein Zusatz-Sample bei y = 0 genügt).
    if (stepY > 1) {
        const DensitySample s = fn(wx, 0, wz, stepY);
        if (s.density > 0.f) {
            ColumnSample out;
            out.height = prevAir; // konservativ: Oberfläche liegt in [1, stepY-1]
            out.top    = s.blockHint;
            out.side   = s.blockHint;
            return out;
        }
    }
    return ColumnSample{}; // leere Spalte
}
