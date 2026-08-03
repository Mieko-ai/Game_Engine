#pragma once
// Reverse-Z + Float-Tiefe (FBO): globaler Laufzeit-Schalter für den Fern-Tiefen-Fix.
//
// Warum: Standard-Z + 24-Bit-Fixpunkt-Tiefe verteilt die Präzision extrem ungleich
// (~z²), sodass große koplanare Fernflächen ab ~3 km unter das Tiefen-Quantum fallen
// und beim Bewegen flimmern (Z-Fighting). Reverse-Z (near→1, far→0) mit einer 32F-
// Tiefentextur (Offscreen-FBO) verteilt die Präzision nahezu gleichmäßig bis zur
// Fernebene und beseitigt das Flimmern.
//
// Header-only Laufzeit-Flag (inline-Funktion mit lokalem static) — von beiden Source-
// Trees erreichbar (Engine_ ist Include-Root). DEFAULT AUS = exakt heutiges Verhalten
// (Default-FB, GL_LESS, Standard-Perspektive); Taste Z schaltet live um (A/B).
//
// Pending/Active-Latch: setReverseZ (Taste Z, mitten im Frame) setzt nur die ABSICHT;
// commitReverseZ (Window::beginScene, am Frame-Anfang) übernimmt sie in den AKTIVEN
// Wert. So lesen alle Frame-Konsumenten (getProjektion, Skybox-Depth-Func, Polygon-
// Offset, beginScene/endScene) EINEN konsistenten Wert — ein Mid-Frame-Toggle kann
// glClipControl/Blit nicht in einem halbkonfigurierten Zustand hinterlassen.
namespace render {

inline bool& reverseZActive()  { static bool v = false; return v; }
inline bool& reverseZPending() { static bool v = false; return v; }

inline bool reverseZ()            { return reverseZActive(); }         // aktiv im Frame
inline void setReverseZ(bool on)  { reverseZPending() = on; }          // Absicht (nächster Frame)
inline void commitReverseZ()      { reverseZActive() = reverseZPending(); } // Frame-Anfang

} // namespace render
