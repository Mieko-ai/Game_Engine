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
