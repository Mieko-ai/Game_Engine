#pragma once
#include <algorithm>
#include <cstdint>
#include <functional>
#include <unordered_map>
#include <utility>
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

// Optionale zweite Abfrage für die acht Halbraum-Zellen eines generierten Voxels.
// Welten ohne halbe Terrainblöcke lassen den Rückruf leer.
using TerrainBlockVolumeFn = std::function<uint8_t(int wx, int wy, int wz)>;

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

// ── Spalten-SPANS (Fernband mit schwebenden Strukturen) ─────────────────────
//
// Eine einzelne Höhe pro Spalte kann Overhangs/Inseln nicht darstellen: alles unter
// der Oberfläche gilt als massiv, und die Fern-Skirts laufen bis zum Boden — eine
// schwebende Plattform bekam dadurch eine Säule nach unten. Spans beschreiben die
// Spalte stattdessen als kleine Liste solider Intervalle.
//
// Reihenfolge: von OBEN nach unten gefüllt (s[0] ist der oberste Span).
// Intervall-Semantik wie ColumnSample::height: solide in [y0, y1).
inline constexpr int kMaxColumnSpans = 4;

struct ColumnSpan {
    int     y0 = 0, y1 = 0;
    BlockId top = 0, side = 0;
};

struct ColumnSpans {
    int        count = 0;
    ColumnSpan s[kMaxColumnSpans];

    void add(int y0, int y1, BlockId top, BlockId side) {
        if (count >= kMaxColumnSpans || y1 <= y0) return;
        s[count++] = ColumnSpan{y0, y1, top, side ? side : top};
    }
};

// Spans arrive from top to bottom. If the fixed cap is reached, keep the three
// highest runs plus the newest lower run. Replacing the last run preserves the
// ground when it arrives; extending its y0 would fill the air gap below a floating
// island and make the far heightfield mistake that island for the ground.
inline void addSpanKeepingGround(ColumnSpans& out, const ColumnSpan& span) {
    if (span.y1 <= span.y0) return;
    const ColumnSpan normalized{span.y0, span.y1, span.top,
                                span.side ? span.side : span.top};
    if (out.count < kMaxColumnSpans) {
        out.add(normalized.y0, normalized.y1, normalized.top, normalized.side);
        return;
    }

    ColumnSpan& lowest = out.s[out.count - 1];
    if (normalized.y0 <= 0 || normalized.y0 < lowest.y0)
        lowest = normalized;
}

using TerrainColumnSpansFn = std::function<ColumnSpans(int wx, int wz)>;

// Adapter: eine klassische Spalte ist genau EIN Span [0, height). Damit läuft der
// Spalten-Pfad (heightGen_) durch dieselbe Span-Implementierung wie die Dichte —
// eine Codebasis, keine zwei Fern-Mesher, die von Hand synchron bleiben müssen.
inline ColumnSpans spansFromColumn(const ColumnSample& c) {
    ColumnSpans out;
    if (c.height > 0)
        out.add(0, std::min(c.height, CHUNK_HEIGHT), c.top, c.side);
    return out;
}

// Dichte → Spans. Wie densityColumn, aber ohne Early-Out beim ersten soliden
// Treffer: die Spalte wird komplett in stepY-Schritten abgetastet und an JEDEM
// Luft↔Solid-Wechsel per Binärsuche exakt aufgelöst. Alle Queries bleiben beim
// groben step (band-limitiert, monoton) — dieselbe Begründung wie in densityColumn.
// PARITÄT: Terrain ohne Overhangs liefert exakt einen Span [0, height) und damit
// bit-identische Fern-Geometrie zu vorher.
inline ColumnSpans densityColumnSpans(const TerrainDensityFn& fn, int wx, int wz, int stepY) {
    ColumnSpans out;
    const int CH = CHUNK_HEIGHT;

    // Obergrenze: erste Luft-Ebene über einem soliden Voxel (exklusiv).
    auto refineTop = [&](int solidY, int airAbove) {
        int lo = solidY, hi = airAbove; // lo solide, hi Luft
        while (hi - lo > 1) {
            const int mid = lo + (hi - lo) / 2;
            if (fn(wx, mid, wz, stepY).density > 0.f) lo = mid; else hi = mid;
        }
        return hi;
    };
    // Untergrenze: unterste solide Ebene eines Runs (inklusiv).
    auto refineBottom = [&](int airBelow, int solidY) {
        int lo = airBelow, hi = solidY; // lo Luft, hi solide
        while (hi - lo > 1) {
            const int mid = lo + (hi - lo) / 2;
            if (fn(wx, mid, wz, stepY).density > 0.f) hi = mid; else lo = mid;
        }
        return hi;
    };
    // Material am obersten Voxel des Runs (nicht am groben Fund-Sample — das läge
    // bis zu stepY-1 tiefer und färbte die Ferne mit Untergrund ein).
    auto runMaterial = [&](int topExcl, BlockId& tb, BlockId& sb) {
        tb = fn(wx, topExcl - 1, wz, stepY).blockHint;
        const int ySide = topExcl - 3; // Flanke knapp unter der Oberfläche (wie densityColumn)
        sb = ySide >= 0 ? fn(wx, ySide, wz, stepY).blockHint : tb;
    };

    // Spans entstehen von OBEN nach unten. Bei Überlauf wird der bisher unterste
    // gespeicherte Lauf durch den neueren, tieferen ersetzt. So bleibt der Grund
    // erhalten, ohne die Luft zwischen Grund und Insel als Festkörper zu füllen.
    auto addSpan = [&out](int y0, int y1, BlockId top, BlockId side) {
        addSpanKeepingGround(out, ColumnSpan{y0, y1, top, side});
    };

    int  prevY     = CH;    // zuletzt betrachtete Ebene (oberhalb: Luft)
    bool prevSolid = false;
    int  runTopExcl = 0;
    BlockId runTop = 0, runSide = 0;

    for (int y = CH - 1; y >= 0; y -= stepY) {
        const bool solid = fn(wx, y, wz, stepY).density > 0.f;
        if (solid && !prevSolid) {
            runTopExcl = refineTop(y, prevY);
            runMaterial(runTopExcl, runTop, runSide);
        } else if (!solid && prevSolid) {
            addSpan(refineBottom(y, prevY), runTopExcl, runTop, runSide);
        }
        prevSolid = solid;
        prevY     = y;
    }
    if (prevSolid) {
        // Bis zum Weltboden durchgehend solide (bzw. unterhalb des letzten
        // Gitterpunkts ungesampelt) → konservativ bis 0 ziehen: nie ein Loch.
        addSpan(0, runTopExcl, runTop, runSide);
    } else if (stepY > 1) {
        // Tail wie in densityColumn: Boden-Spalten unterhalb des tiefsten
        // Gitterpunkts nicht verpassen.
        if (fn(wx, 0, wz, stepY).density > 0.f) {
            const int topExcl = refineTop(0, prevY);
            BlockId tb, sb;
            runMaterial(topExcl, tb, sb);
            addSpan(0, topExcl, tb, sb);
        }
    }
    return out;
}

// ── Spieler-Edits im Fernband ───────────────────────────────────────────────
//
// Das Fernband baut aus der Dichtefunktion und kennt deshalb keine Voxel — gebaute
// Strukturen wären dort unsichtbar. Der Fern-Build bekommt daher einen Index der
// Edits seines Bereichs (Weltspalte → (y, Block)) und legt sie über die Spans.
inline int64_t columnKey(int wx, int wz) {
    return (static_cast<int64_t>(wx) << 32) | static_cast<uint32_t>(wz);
}
using ColumnEditIndex = std::unordered_map<int64_t, std::vector<std::pair<int, BlockId>>>;

// Legt die Edits einer Spalte über deren dichte-abgeleitete Spans und extrahiert
// die Spans neu. Exakt über eine Materialmaske der Spalte; nur EDITIERTE Spalten
// nehmen diesen Pfad, deshalb ist die volle Spaltenauflösung hier bezahlbar.
inline ColumnSpans applyColumnEdits(const ColumnSpans& base,
                                    const std::vector<std::pair<int, BlockId>>& edits) {
    const int CH = CHUNK_HEIGHT;
    BlockId mat[CHUNK_HEIGHT] = {}; // 0 = Luft
    for (int i = 0; i < base.count; ++i) {
        const ColumnSpan& sp = base.s[i];
        const int lo = std::max(0, sp.y0), hi = std::min(sp.y1, CH);
        for (int y = lo; y < hi; ++y) mat[y] = sp.side ? sp.side : sp.top;
        if (hi - 1 >= lo) mat[hi - 1] = sp.top ? sp.top : sp.side; // Oberflächenmaterial
    }
    for (const auto& [y, block] : edits)
        if (y >= 0 && y < CH) mat[y] = block; // gesetzt ODER abgebaut (0)

    ColumnSpans out;
    int y = CH - 1;
    while (y >= 0) {
        while (y >= 0 && mat[y] == 0) --y;
        if (y < 0) break;
        const int y1 = y + 1;                    // exklusive Oberkante
        while (y >= 0 && mat[y] != 0) --y;
        const int y0 = y + 1;
        addSpanKeepingGround(out, ColumnSpan{
            y0, y1, mat[y1 - 1], mat[std::max(y0, y1 - 3)]});
    }
    return out;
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

    // Das letzte Teilintervall darf kürzer als L sein; die Höhe muss nicht durch
    // das gewählte Lattice teilbar sein.
    const int PX = (CS + L - 1) / L + 1; // Gitterpunkte inkl. Ebene CS
    const int PY = (CH + L - 1) / L + 1; // Gitterpunkte inkl. Ebene CH
    std::vector<float>   dens(static_cast<size_t>(PX) * PX * PY);
    std::vector<BlockId> hint(static_cast<size_t>(PX) * PX * PY);
    auto gi = [PX](int ix, int iy, int iz) {
        return (static_cast<size_t>(iy) * PX + iz) * PX + ix;
    };
    for (int iy = 0; iy < PY; ++iy)
        for (int iz = 0; iz < PX; ++iz)
            for (int ix = 0; ix < PX; ++ix) {
                const DensitySample s = fn(baseX + std::min(ix * L, CS),
                                           std::min(iy * L, CH),
                                           baseZ + std::min(iz * L, CS), L);
                dens[gi(ix, iy, iz)] = s.density;
                hint[gi(ix, iy, iz)] = s.blockHint;
            }

    for (int x = 0; x < CS; ++x) {
        const int   ix = x / L;
        const int   x0 = ix * L;
        const int   x1 = std::min((ix + 1) * L, CS);
        const float fx = static_cast<float>(x - x0) / static_cast<float>(x1 - x0);
        for (int z = 0; z < CS; ++z) {
            const int   iz = z / L;
            const int   z0 = iz * L;
            const int   z1 = std::min((iz + 1) * L, CS);
            const float fz = static_cast<float>(z - z0) / static_cast<float>(z1 - z0);
            int topY = -1;
            for (int y = 0; y < CH; ++y) {
                const int   iy = y / L;
                const int   y0 = iy * L;
                const int   y1 = std::min((iy + 1) * L, CH);
                const float fy = static_cast<float>(y - y0) / static_cast<float>(y1 - y0);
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

// Gibt Randblöcken des Terrains ihre 2×2×2-Form. Blöcke im Inneren bleiben voll.
// Läuft im Chunk-Worker, bevor Spieleränderungen angewendet werden.
inline void applyDensityBlockVolumes(std::vector<BlockId>& blocks,
                                     std::vector<Block_Data>& blockData,
                                     int chunkX, int chunkZ,
                                     const TerrainBlockVolumeFn& volumeAt) {
    if (!volumeAt) return;

    const int CS = CHUNK_SIZE, CH = CHUNK_HEIGHT;
    const int baseX = chunkX * CS;
    const int baseZ = chunkZ * CS;
    auto index = [CS](int x, int y, int z) {
        return static_cast<size_t>(y) * CS * CS + static_cast<size_t>(z) * CS + x;
    };

    for (int y = 0; y < CH; ++y) {
        for (int z = 0; z < CS; ++z) {
            for (int x = 0; x < CS; ++x) {
                const size_t i = index(x, y, z);
                if (blocks[i] == Air) continue;

                const bool surface = x == 0 || x == CS - 1 || z == 0 || z == CS - 1 ||
                                     y == 0 || y == CH - 1 ||
                                     blocks[index(std::max(0, x - 1), y, z)] == Air ||
                                     blocks[index(std::min(CS - 1, x + 1), y, z)] == Air ||
                                     blocks[index(x, y, std::max(0, z - 1))] == Air ||
                                     blocks[index(x, y, std::min(CS - 1, z + 1))] == Air ||
                                     (y > 0 && blocks[index(x, y - 1, z)] == Air) ||
                                     (y + 1 < CH && blocks[index(x, y + 1, z)] == Air);
                if (!surface) continue;

                const uint8_t volume = volumeAt(baseX + x, y, baseZ + z);
                if (volume == 0) {
                    blocks[i] = Air;
                } else if (volume != 0xFF) {
                    if (blockData.empty()) blockData.assign(blocks.size(), Block_Data{});
                    blockData[i].blockVolume = volume;
                }
            }
        }
    }
}
