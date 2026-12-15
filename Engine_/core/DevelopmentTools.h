#pragma once

#include <array>

namespace development {

// Rand-Overlay der Bloecke (block.json "overlay"). KEIN Dev-only-Schalter: das
// Overlay ist ein regulaeres Render-Feature, game.json setzt den Startwert.
// Reiner Fragment-Shader-Schalter - wirkt sofort, ohne Remesh, denn die
// Kantenmaske liegt unabhaengig davon im Mesh.
inline bool blockOverlayEnabled = true;

#if defined(GAME_DEV_LOD_COLORS)
// GAME_DEV_LOD_COLORS aktiviert die Funktion im Build; im Entwicklungsbuild
// startet sie sichtbar und kann zur Laufzeit im Debug-Menue ausgeschaltet werden.
inline bool chunkLodColorsEnabled = false;
inline std::array<int, 5> chunkLodBands{2, 5, 9, 15, 21};
inline int chunkLodFullRadius = 24;
inline int chunkLodRenderDistance = 100;
inline int chunkLodFarChunkBand = 24;
inline bool chunkLodRegionFarEnabled = false;
#endif

} // namespace development
