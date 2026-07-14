#pragma once
#include <algorithm>
#include <functional>
#include <vector>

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

// Leitet die Spalten-Sicht aus der Dichte ab (Fernband-Adapter): Grob-Scan von
// oben in stepY-Schritten bis zum ersten soliden Sample, dann Binärsuche zwischen
// Fund und letzter Luft-Ebene → EXAKTE Oberfläche in O(log stepY) Zusatz-Samples.
// Alle Queries bleiben beim groben step: dieselbe band-limitierte Dichte wie der
// Scan (monoton, Höhlen ausgeblendet) — sonst könnte die Binärsuche in einer nur
// bei step 1 existierenden Höhle landen und die Höhe unterschätzen (Nahtloch).
// top = blockHint AM obersten soliden Voxel — wichtig: das Fund-Sample des
// Grob-Scans läge bis zu stepY-1 Blöcke unter der Oberfläche und würde die
// Fern-Tiles mit Untergrund-Material einfärben (grau statt Gras).
// side = blockHint ein stepY tiefer (Flanken/Skirts). Bei stepY = 1 exakt der
// klassische Spalten-Scan (height = y_s + 1).
inline ColumnSample densityColumn(const TerrainDensityFn& fn, int wx, int wz, int stepY) {
    auto refine = [&](int solidY, int airAbove) {
        int lo = solidY, hi = airAbove; // Invariante: lo solide, hi Luft (bzw. CH)
        while (hi - lo > 1) {
            const int mid = lo + (hi - lo) / 2;
            if (fn(wx, mid, wz, stepY).density > 0.f) lo = mid; else hi = mid;
        }
        ColumnSample out;
        out.height = hi; // exakt (Binärsuche) — Skirts/skirtFloor sichern die Nähte
        out.top    = fn(wx, lo, wz, stepY).blockHint;
        // Flanken-Material KNAPP unter der Oberfläche (nicht ein stepY tiefer):
        // Fern-Skirts sollen aussehen wie Nahband-Klippen (Erde direkt unter dem
        // Gras), nicht wie Tiefengestein — sonst kippt die Ferne bei flachem
        // Blickwinkel ins Grau, weil dort überwiegend Wände sichtbar sind.
        const int ySide = lo - 2;
        out.side   = ySide >= 0 ? fn(wx, ySide, wz, stepY).blockHint : out.top;
        return out;
    };

    int prevAir = CHUNK_HEIGHT; // letztes als Luft gesehenes y (exklusive Obergrenze)
    for (int y = CHUNK_HEIGHT - 1; y >= 0; y -= stepY) {
        if (fn(wx, y, wz, stepY).density > 0.f)
            return refine(y, prevAir);
        prevAir = y;
    }
    // Tail: der Scan endet bei y = stepY-1 — Boden-Spalten unterhalb des tiefsten
    // Gitterpunkts nicht verpassen (ein Zusatz-Sample bei y = 0 genügt).
    if (stepY > 1 && fn(wx, 0, wz, stepY).density > 0.f)
        return refine(0, prevAir);
    return ColumnSample{}; // leere Spalte
}

// Dichte → Voxel in ein rohes Block-Array (CS·CS·CH, vor-genullt erwartet;
// Layout wie Chunk::index: y*CS² + z*CS + x). Bewusst Chunk-frei, damit die
// Loader-Worker die Generierung selbst ausführen können (kein Fill-Stall auf
// dem Update-Thread). WorldBase::fillChunkFromDensity ist ein dünner Wrapper.
//
// Semantik: lattice = 1 → exakt pro Voxel (ein fn-Call, Paritäts-Referenz).
// lattice > 1 → Dichte an Gitterpunkten (Abstand lattice, inkl. Abschlussebenen
// x/z = CS und y = CH) samplen, pro Voxel trilinear in float interpolieren,
// Schwellwert > 0 erst danach. Material: blockHint des nächsten Gitterpunkts
// (IDs werden nie interpoliert); zusätzlich pro Spalte EIN Exakt-Sample am
// obersten soliden Voxel für den autoritativen Top-Block — reine Material-
// Korrektur, es wird nie gecarvt. Gitter ist chunk-aligned → keine Risse.
inline void densityFillBlocks(std::vector<BlockId>& blocks, int chunkX, int chunkZ,
                              const TerrainDensityFn& fn, int lattice) {
    const int CS    = CHUNK_SIZE, CH = CHUNK_HEIGHT;
    const int L     = std::max(1, lattice);
    const int baseX = chunkX * CS;
    const int baseZ = chunkZ * CS;
    auto bi = [CS](int x, int y, int z) {
        return static_cast<size_t>(y) * CS * CS + static_cast<size_t>(z) * CS + x;
    };

    if (L == 1) {
        for (int x = 0; x < CS; ++x)
            for (int z = 0; z < CS; ++z)
                for (int y = 0; y < CH; ++y) {
                    const DensitySample s = fn(baseX + x, y, baseZ + z, 1);
                    if (s.density > 0.f) blocks[bi(x, y, z)] = s.blockHint;
                }
        return;
    }

    const int PX = CS / L + 1; // Gitterpunkte je XZ-Achse (inkl. Ebene CS)
    const int PY = CH / L + 1; // inkl. Ebene CH (fn-Kontrakt erlaubt wy = CH)
    std::vector<float>   dens(static_cast<size_t>(PX) * PX * PY);
    std::vector<BlockId> hint(static_cast<size_t>(PX) * PX * PY);
    auto gi = [PX](int ix, int iy, int iz) {
        return (static_cast<size_t>(iy) * PX + iz) * PX + ix;
    };
    for (int iy = 0; iy < PY; ++iy)
        for (int iz = 0; iz < PX; ++iz)
            for (int ix = 0; ix < PX; ++ix) {
                const DensitySample s = fn(baseX + ix * L, iy * L, baseZ + iz * L, L);
                dens[gi(ix, iy, iz)] = s.density;
                hint[gi(ix, iy, iz)] = s.blockHint;
            }

    const float invL = 1.f / static_cast<float>(L);
    for (int x = 0; x < CS; ++x) {
        const int   ix = x / L;
        const float fx = static_cast<float>(x - ix * L) * invL;
        for (int z = 0; z < CS; ++z) {
            const int   iz = z / L;
            const float fz = static_cast<float>(z - iz * L) * invL;
            int topY = -1;
            for (int y = 0; y < CH; ++y) {
                const int   iy = y / L;
                const float fy = static_cast<float>(y - iy * L) * invL;
                const float d000 = dens[gi(ix,     iy,     iz    )];
                const float d100 = dens[gi(ix + 1, iy,     iz    )];
                const float d001 = dens[gi(ix,     iy,     iz + 1)];
                const float d101 = dens[gi(ix + 1, iy,     iz + 1)];
                const float d010 = dens[gi(ix,     iy + 1, iz    )];
                const float d110 = dens[gi(ix + 1, iy + 1, iz    )];
                const float d011 = dens[gi(ix,     iy + 1, iz + 1)];
                const float d111 = dens[gi(ix + 1, iy + 1, iz + 1)];
                const float d0 = (d000 * (1.f - fx) + d100 * fx) * (1.f - fz)
                               + (d001 * (1.f - fx) + d101 * fx) * fz;
                const float d1 = (d010 * (1.f - fx) + d110 * fx) * (1.f - fz)
                               + (d011 * (1.f - fx) + d111 * fx) * fz;
                if (d0 * (1.f - fy) + d1 * fy <= 0.f) continue;
                // Material vom nächsten Gitterpunkt; liefert der 0 (Luft-Sample
                // knapp über der Oberfläche), auf die untere Zellecke ausweichen.
                const int nx = std::min((x + L / 2) / L, PX - 1);
                const int ny = std::min((y + L / 2) / L, PY - 1);
                const int nz = std::min((z + L / 2) / L, PX - 1);
                BlockId b = hint[gi(nx, ny, nz)];
                if (!b) b = hint[gi(ix, iy, iz)];
                if (!b) continue; // kein sinnvolles Material → Luft lassen
                blocks[bi(x, y, z)] = b;
                topY = y;
            }
            if (topY >= 0) {
                const DensitySample s = fn(baseX + x, topY, baseZ + z, 1);
                if (s.density > 0.f && s.blockHint != 0)
                    blocks[bi(x, topY, z)] = s.blockHint;
            }
        }
    }
}
