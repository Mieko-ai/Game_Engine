#pragma once

// Leichtgewichtige Per-Frame-Render-Statistik (render thread only).
// beginFrame() am Frame-Anfang; die Draw-Pfade inkrementieren die Zähler.
// Dient als Vorher/Nachher-Messung für das Region-Batching (Phase 1).
namespace drawstats {

inline int drawCalls      = 0; // glDraw*/glMultiDraw*-Aufrufe
inline int subDraws       = 0; // Einzel-Draws innerhalb von MultiDraws (Chunks)
inline int occlQueries    = 0; // Occlusion-Box-Queries
inline int farRegionDraws = 0; // gezeichnete Fern-Region-Tiles (Phase 3)

// Ergebnis des letzten Frames (von beginFrame() umkopiert, für Anzeige/Log).
inline int lastDrawCalls      = 0;
inline int lastSubDraws       = 0;
inline int lastOcclQueries    = 0;
inline int lastFarRegionDraws = 0;

inline void beginFrame() {
    lastDrawCalls      = drawCalls;
    lastSubDraws       = subDraws;
    lastOcclQueries    = occlQueries;
    lastFarRegionDraws = farRegionDraws;
    drawCalls = subDraws = occlQueries = farRegionDraws = 0;
}

} // namespace drawstats
