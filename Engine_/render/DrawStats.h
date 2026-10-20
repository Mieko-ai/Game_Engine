#pragma once

// Leichtgewichtige Per-Frame-Render-Statistik (render thread only).
// beginFrame() am Frame-Anfang; die Draw-Pfade inkrementieren die Zähler.
// Dient als Vorher/Nachher-Messung für das Region-Batching (Phase 1).
namespace drawstats {

inline int drawCalls      = 0; // glDraw*/glMultiDraw*-Aufrufe
inline int subDraws       = 0; // Einzel-Draws innerhalb von MultiDraws (Chunks)
// Davon Fernband-Tiles (Heightmap statt echter Voxel). Trennt die zwei Quellen
// der Draw-Last: Nahband-Chunks lassen sich nur über die Renderdistanz senken,
// Fern-Tiles zusätzlich über die Breite des Chunk-Tile-Bands (farChunkBandChunks)
// — jenseits davon zeichnet EIN MultiDrawIndirect die ganze Region.
inline int subDrawsFar    = 0;
inline int occlQueries    = 0; // Occlusion-Box-Queries
inline int farRegionDraws = 0; // gezeichnete Fern-Region-Tiles (Phase 3)

// Ergebnis des letzten Frames (von beginFrame() umkopiert, für Anzeige/Log).
inline int lastDrawCalls      = 0;
inline int lastSubDraws       = 0;
inline int lastSubDrawsFar    = 0;
inline int lastOcclQueries    = 0;
inline int lastFarRegionDraws = 0;

// ── Frame-Zeit-Fenster (Render-Thread) ──────────────────────────────────────
// Ein Stutter ist ein einzelner langer Frame, kein schlechter Mittelwert — der
// Mittelwert allein verrät ihn nicht. Deshalb über das Log-Fenster: Anzahl,
// Mittel, schlechtester Frame und wie viele Frames über 2x/4x Mittel lagen.
inline double frameMsSum   = 0.0;
inline double frameMsWorst = 0.0;
inline int    frameCount   = 0;
inline int    frameSpikes2 = 0;  // > 2x des laufenden Mittels
inline int    frameSpikes4 = 0;  // > 4x
inline double lastFrameMs  = 0.0;

// GPU-Buchhaltung des Frames: Upload-/Kopier-Bytes sind die heissesten
// Stutter-Kandidaten (Buffer-Growth kopiert die ganze alte Kapazitaet).
inline size_t frameUploadBytes = 0;
// Tatsächlich auf dem Render-Thread im GPU-Upload verbrachte Zeit. Bytes sind
// ein schlechter Kostenschätzer: eine Buffer-Neuanlage oder ein glBufferSubData
// in einen gerade gezeichneten Buffer kostet Treiber-Synchronisation, kein
// Kopieren. Deshalb wird nach ZEIT budgetiert und die Zeit hier mitgeschrieben.
inline double frameUploadMs = 0.0;
inline double worstUploadMs = 0.0;
// CPU-Zeit, die der Render-Thread im Chunk-Draw-SUBMIT verbringt (Cull-Schleifen
// + glMultiDraw*-Aufrufe), ohne Uploads. Trennt die zwei möglichen Ursachen einer
// hohen Frame-Zeit: liegt drawMs nahe an der Frame-Zeit, limitiert die Anzahl der
// Sub-Draws (CPU/Treiber); ist drawMs klein, wartet der Frame auf die GPU.
inline double frameDrawMs = 0.0;
inline double drawMsSum   = 0.0;
inline double worstDrawMs = 0.0;
inline size_t worstUploadBytes = 0;
inline int    frameGrowths     = 0;
inline int    windowGrowths    = 0;
inline int    windowCompactions = 0;

inline void addFrameTime(double ms) {
    lastFrameMs = ms;
    const double mean = frameCount > 0 ? frameMsSum / frameCount : ms;
    if (frameCount > 8) {
        if (ms > 4.0 * mean)      ++frameSpikes4;
        else if (ms > 2.0 * mean) ++frameSpikes2;
    }
    frameMsSum += ms;
    ++frameCount;
    if (ms > frameMsWorst) frameMsWorst = ms;
    if (frameUploadBytes > worstUploadBytes) worstUploadBytes = frameUploadBytes;
    if (frameUploadMs > worstUploadMs) worstUploadMs = frameUploadMs;
    frameUploadMs = 0.0;
    drawMsSum += frameDrawMs;
    if (frameDrawMs > worstDrawMs) worstDrawMs = frameDrawMs;
    frameDrawMs = 0.0;
    windowGrowths += frameGrowths;
    frameUploadBytes = 0;
    frameGrowths     = 0;
}

inline void resetFrameWindow() {
    frameMsSum = frameMsWorst = 0.0;
    frameCount = frameSpikes2 = frameSpikes4 = 0;
    worstUploadBytes = 0;
    worstUploadMs = 0.0;
    drawMsSum = worstDrawMs = 0.0;
    windowGrowths = windowCompactions = 0;
}

inline void beginFrame() {
    lastDrawCalls      = drawCalls;
    lastSubDraws       = subDraws;
    lastSubDrawsFar    = subDrawsFar;
    lastOcclQueries    = occlQueries;
    lastFarRegionDraws = farRegionDraws;
    drawCalls = subDraws = occlQueries = farRegionDraws = subDrawsFar = 0;
}

} // namespace drawstats
