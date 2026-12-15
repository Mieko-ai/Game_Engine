#pragma once
// Spiel-/Render-Konfiguration aus assets/MiekoEngine/config/game.json.
// Fehlt die Datei oder ist sie kaputt: Defaults + Warnung, das Spiel läuft weiter.
// Geladen in WorldBase::setUpWorld VOR setFarPlane — Far-Plane, Fog und Streaming
// leiten sich aus renderDistanceChunks ab.

#include <algorithm>
#include <array>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

#include "core/JsonParser.h"

namespace game {

// 4 freie Vertex-Bits (3..0) tragen den Render-Layer → maximal 16.
inline constexpr int kMaxRenderLayers = 16;

struct LayerConfig {
    std::string name;
    int maxDistanceChunks = -1; // Chebyshev-Chunks; -1 = nie ausblenden
};

struct GameConfig {
    // Bildsynchronisation. Der Render-Thread lief bisher ungebremst (~1000 FPS
    // bei 120 Hz Simulation), was Tearing erzeugt und Strom verheizt, ohne die
    // Bewegung glatter zu machen — glatt wird sie durch die Interpolation im
    // Entity-Shader. Mit VSync ist das Frame-Pacing zusaetzlich gleichmaessig.
    // ACHTUNG beim Messen: drawstats' frametime-mean zeigt dann die
    // Bildwiederholzeit (~16,6 ms bei 60 Hz), nicht mehr die Renderarbeit.
    bool vsync = true;
    int renderDistanceChunks  = 100;
    int fullVoxelRadiusChunks = 24;
    // Obergrenzen der LOD-Bänder 0/1/3/4/5 (dahinter LOD 6) — desiredLodForDistance.
    std::array<int, 5> lodBands{2, 5, 9, 15, 21};
    // Abtastgitter für fillChunkFromDensity (Blöcke zwischen Dichte-Samples,
    // trilinear interpoliert). Nur 1/2/4/8 — X/Z sind Teiler von CHUNK_SIZE;
    // am oberen Y-Rand wird ein kürzeres letztes Intervall unterstützt.
    // 1 = exakt pro Voxel (32k Evals/Chunk, teuer),
    // 4 = Default (~1,1k Evals, glättet Formen leicht, Band-Limit ab step 4).
    int densityLattice = 4;
    // Blockierendes Start-Preload (WorldBase::waitForLoadedChunks): Radius in
    // Chunks um die Kamera, der VOR dem ersten Frame generiert, gemesht und
    // auf die GPU geladen wird. 0 = aus; geklemmt auf fullVoxelRadiusChunks.
    int preloadRadiusChunks = 12;
    // ── Streaming-/Upload-Durchsatz (L5) ─────────────────────────────────────
    // Höher = Chunks erscheinen schneller, kostet aber mehr Commit-/Upload-Last.
    // streamBudgetPerTick = neu angeforderte Nahband-Chunks pro Stream-Scan;
    // gpuUploadBudgetMB   = MB Mesh-Upload pro Frame (Byte-Budget in RegionMeshStore/
    // MeshLibrary; Growth/Compaction zählen seit L1 mit → keine Burst-Ruckler).
    int streamBudgetPerTick = 128;
    int gpuUploadBudgetMB   = 6;
    // Mip-LOD-Bias für die Nahband-Textur (chunkSampler). Gegen Moiré/Aliasing auf
    // texturiertem Boden bei streifendem Blick: höher = frühere (gröbere) Mip-Stufe
    // → weniger Flimmern, dafür minimal weicher. Anisotropie ist bereits auf HW-Max.
    // 0 = aus/schärfst (aliast), ~1.0 = guter Default, 2+ = deutlich weicher.
    float chunkTextureLodBias = 1.0f;
    // Startpunkt der Textur→Flat-Überblendung, als Anteil der LOD3→LOD4-Band-
    // grenze (lodBands[2]). Genau dort wechselt ein Chunk vom texturierten in den
    // flat-gefärbten Mesh — vorher war das ein harter Ring mitten im ungenebelten
    // Bild. Der Shader blendet die Textur über [pct·Grenze, Grenze] auf exakt die
    // Palette-Farbe des Flat-Pfads, also ist an der Grenze selbst nichts mehr zu
    // sehen. Kleiner = längeres, weicheres Fenster (Textur endet früher);
    // 1.0 = aus (harter Wechsel wie vorher).
    float textureFadePct = 0.55f;
    // Rand-Overlay der Blöcke (block.json "overlay"): Startwert des Schalters,
    // zur Laufzeit im Debug-Menü umschaltbar. Reiner Fragment-Shader-Schalter —
    // aus kostet nichts extra, die Kantenmaske steckt trotzdem im Mesh, sobald
    // irgendein Blocktyp der Welt ein Overlay trägt.
    bool blockOverlayBorder = true;
    // ── Nahtlose LOD-Übergänge / Fernfeld-Kaschierung ────────────────────────
    // Fog-Grenzen in Chunks (Chebyshev-Distanz). -1 = aus renderDistanceChunks
    // ableiten (end = 0,95·rd, start = 0,6·end — altes Verhalten). Explizit
    // setzen, um das Fernfeld härter über Fog/Aerial zu maskieren, wenn die
    // Renderdistanz weit über die Nah-Übergänge hinaus geschoben wird.
    float fogStartChunks = -1.f;
    float fogEndChunks   = -1.f;
    // Haze-Vorstufe des Fogs ("in Stufen"): eigene Rampe, die deutlich vor der
    // Horizont-Rampe einsetzt und bei fogHazeMax (0..1) SÄTTIGT statt zuzuziehen.
    // Legt einen Dunstschleier über das grobe LOD hinter dem Nahband, lässt
    // Silhouetten aber stehen. fogHazeMax 0 = aus; Start/End -1 = ableiten
    // (Start = 0,8·fullVoxelRadius, End = 2·fullVoxelRadius).
    float fogHazeStartChunks = -1.f;
    float fogHazeEndChunks   = -1.f;
    float fogHazeMax         = 0.f;
    // Cross-Fade-Fensterlänge (Sekunden) für diskrete LOD-Swaps im Nahband.
    float lodFadeSeconds = 1.0f;
    // Einblend-Fensterlänge (Sekunden) für NEU erscheinende Chunks: sie blenden
    // per Alpha von 0 auf 1 ein, statt hart aufzupoppen. Gilt auch für den
    // LOD-Cross-Fade-Partner. 0 = aus (altes Sofort-Erscheinen).
    float chunkAppearFadeSeconds = 0.8f;
    // Breite der Geomorph-Zone pro Fern-Stufe in Chunks (Fernband-CDLOD).
    int   farMorphBandChunks = 8;
    // Höchstes LOD, in dem Sub-Block-Formen (Block_Data::blockVolume, z.B. Half
    // Slabs) noch als solche gemesht werden; darüber zählt ein Teilblock als
    // Vollblock. Der Sub-Block-Mesher kostet das 8-fache Sample-Volumen und legt
    // Flächen frei, die sonst weggecullt würden — beides schlägt auf Meshing-Zeit
    // und GPU-Upload durch. -1 = nie, 3 = im ganzen texturierten Nahband.
    int   blockVolumeMaxLod = 1;
    // Anteil der Renderdistanz, der GEZEICHNET wird. Geladen/gemesht wird immer
    // der volle Radius — das äußerste Stück bleibt nur ungezeichnet, damit der
    // Ring beim Vorwärtsfliegen fertig ist, bevor er sichtbar wird (kein Pop-in
    // an der Sichtgrenze). 1.0 = zeichnen bis zur Ladegrenze (altes Verhalten).
    float renderDistanceDrawPct = 0.95f;
    // Relative terrain curvature: 0.01 lowers the visible horizon by about 1%
    // of the view radius; 0 disables the effect.
    float terrainCurvature = 0.01f;
    // Breite des chunk-granularen Fernband-Rings in Chunks (hinter dem Nahband).
    // Jedes Tile darin kostet einen eigenen Sub-Draw; dahinter zeichnet EIN
    // Indirect-Call alle Region-Tiles. Kleiner = weniger Draw-Calls, aber die
    // gröberen 16-Block-Zellen setzen früher ein.
    int   farChunkBandChunks = 24;
    // Zeitbudget pro Frame für GPU-Chunk-Uploads in Millisekunden. Der Upload
    // MUSS auf dem Render-Thread laufen (GL-Kontext) und synchronisiert gegen
    // laufende Draws — das ist die Stutter-Quelle beim Nachladen, nicht das
    // Meshing (das läuft auf Workern). 0 = aus (nur gpuUploadBudgetMB).
    float gpuUploadBudgetMs = 2.0f;
    // Index = Render-Layer. 0..2 sind fest verdrahtet (die Render-Technik hängt am
    // Index): SOLID=Opaque, CUTOUT=Alpha-Discard, TRANSPARENT=Blending-Pass.
    // Weitere Einträge (bis 16) sind Zusatz-Layer für später (OBJ-/Deko-Pässe).
    std::vector<LayerConfig> layers{{"SOLID", -1}, {"CUTOUT", -1}, {"TRANSPARENT", -1}};

    int layerIndexFor(const std::string& name) const {
        for (size_t i = 0; i < layers.size(); ++i)
            if (layers[i].name == name) return static_cast<int>(i);
        return -1;
    }

    static GameConfig load(const std::string& path);
};

inline GameConfig GameConfig::load(const std::string& path) {
    GameConfig cfg;
    json::NodePtr root;
    try {
        root = json::parseFile(path);
    } catch (const std::exception& e) {
        std::cerr << "[GameConfig] " << e.what() << " — Defaults aktiv." << std::endl;
        return cfg;
    }
    if (!root || root->kind != json::Node::Kind::Object) {
        std::cerr << "[GameConfig] " << path << ": kein JSON-Objekt — Defaults aktiv."
                  << std::endl;
        return cfg;
    }

    auto numOr = [&](const char* key, int fallback) {
        auto it = root->obj.find(key);
        return (it != root->obj.end() && it->second->kind == json::Node::Kind::Num)
                   ? static_cast<int>(it->second->n)
                   : fallback;
    };
    cfg.renderDistanceChunks  = std::max(4, numOr("renderDistanceChunks", cfg.renderDistanceChunks));
    cfg.fullVoxelRadiusChunks = std::max(2, numOr("fullVoxelRadiusChunks", cfg.fullVoxelRadiusChunks));

    // Auf die erlaubten Teiler {1,2,4,8} snappen — krumme Werte rissen das Gitter.
    cfg.densityLattice = std::clamp(numOr("densityLattice", cfg.densityLattice), 1, 8);
    if      (cfg.densityLattice > 4) cfg.densityLattice = 8;
    else if (cfg.densityLattice > 2) cfg.densityLattice = 4;

    cfg.preloadRadiusChunks = std::clamp(numOr("preloadRadiusChunks", cfg.preloadRadiusChunks),
                                         0, cfg.fullVoxelRadiusChunks);
    cfg.streamBudgetPerTick = std::max(1, numOr("streamBudgetPerTick", cfg.streamBudgetPerTick));
    cfg.gpuUploadBudgetMB   = std::max(1, numOr("gpuUploadBudgetMB", cfg.gpuUploadBudgetMB));

    auto boolOr = [&](const char* key, bool fallback) {
        auto it = root->obj.find(key);
        return (it != root->obj.end() && it->second->kind == json::Node::Kind::Bool)
                   ? it->second->b
                   : fallback;
    };
    cfg.vsync = boolOr("vsync", cfg.vsync);

    auto fnumOr = [&](const char* key, float fallback) {
        auto it = root->obj.find(key);
        return (it != root->obj.end() && it->second->kind == json::Node::Kind::Num)
                   ? static_cast<float>(it->second->n)
                   : fallback;
    };
    cfg.fogStartChunks     = fnumOr("fogStartChunks", cfg.fogStartChunks);
    cfg.fogEndChunks       = fnumOr("fogEndChunks", cfg.fogEndChunks);
    cfg.fogHazeStartChunks = fnumOr("fogHazeStartChunks", cfg.fogHazeStartChunks);
    cfg.fogHazeEndChunks   = fnumOr("fogHazeEndChunks", cfg.fogHazeEndChunks);
    cfg.fogHazeMax         = std::clamp(fnumOr("fogHazeMax", cfg.fogHazeMax), 0.f, 1.f);
    cfg.lodFadeSeconds     = std::max(0.f, fnumOr("lodFadeSeconds", cfg.lodFadeSeconds));
    cfg.chunkAppearFadeSeconds =
        std::max(0.f, fnumOr("chunkAppearFadeSeconds", cfg.chunkAppearFadeSeconds));
    cfg.blockVolumeMaxLod  = numOr("blockVolumeMaxLod", cfg.blockVolumeMaxLod);
    cfg.renderDistanceDrawPct = std::clamp(
        fnumOr("renderDistanceDrawPct", cfg.renderDistanceDrawPct), 0.1f, 1.0f);
    cfg.terrainCurvature = std::clamp(
        fnumOr("terrainCurvature", cfg.terrainCurvature), 0.f, 0.05f);
    cfg.farChunkBandChunks = std::max(0, numOr("farChunkBandChunks",
                                               cfg.farChunkBandChunks));
    cfg.gpuUploadBudgetMs  = std::max(0.f, fnumOr("gpuUploadBudgetMs",
                                                  cfg.gpuUploadBudgetMs));
    cfg.farMorphBandChunks = std::max(0, numOr("farMorphBandChunks", cfg.farMorphBandChunks));
    cfg.chunkTextureLodBias = std::clamp(fnumOr("chunkTextureLodBias", cfg.chunkTextureLodBias), 0.f, 4.f);
    cfg.textureFadePct      = std::clamp(fnumOr("textureFadePct", cfg.textureFadePct), 0.f, 1.f);
    cfg.blockOverlayBorder  = boolOr("blockOverlayBorder", cfg.blockOverlayBorder);

    if (auto it = root->obj.find("lodBands");
        it != root->obj.end() && it->second->kind == json::Node::Kind::Array) {
        const auto& a = it->second->arr;
        for (size_t i = 0; i < cfg.lodBands.size() && i < a.size(); ++i)
            if (a[i]->kind == json::Node::Kind::Num)
                cfg.lodBands[i] = static_cast<int>(a[i]->n);
        // Monotonie erzwingen — eine kaputte Reihenfolge risse Lücken in die Bänder.
        for (size_t i = 1; i < cfg.lodBands.size(); ++i)
            cfg.lodBands[i] = std::max(cfg.lodBands[i], cfg.lodBands[i - 1] + 1);
    }

    if (auto it = root->obj.find("layers");
        it != root->obj.end() && it->second->kind == json::Node::Kind::Array) {
        // Die drei festen Layer stehen IMMER auf Index 0..2 (Technik hängt am
        // Index); die Datei kann nur ihre Distanzen setzen und weitere anhängen.
        std::vector<LayerConfig> merged{{"SOLID", -1}, {"CUTOUT", -1}, {"TRANSPARENT", -1}};
        for (const auto& ln : it->second->arr) {
            if (!ln || ln->kind != json::Node::Kind::Object) continue;
            LayerConfig lc;
            if (auto n = ln->obj.find("name");
                n != ln->obj.end() && n->second->kind == json::Node::Kind::Str)
                lc.name = n->second->s;
            if (auto d = ln->obj.find("maxDistanceChunks");
                d != ln->obj.end() && d->second->kind == json::Node::Kind::Num)
                lc.maxDistanceChunks = static_cast<int>(d->second->n);
            if (lc.name.empty()) continue;

            bool isFixed = false;
            for (int f = 0; f < 3; ++f)
                if (lc.name == merged[f].name) {
                    merged[f].maxDistanceChunks = lc.maxDistanceChunks;
                    isFixed = true;
                    break;
                }
            if (!isFixed) {
                if (static_cast<int>(merged.size()) >= kMaxRenderLayers) {
                    std::cerr << "[GameConfig] mehr als " << kMaxRenderLayers
                              << " Layer — '" << lc.name << "' ignoriert." << std::endl;
                    continue;
                }
                merged.push_back(std::move(lc));
            }
        }
        cfg.layers = std::move(merged);
    }

    std::cout << "[GameConfig] " << path << ": rd=" << cfg.renderDistanceChunks
              << " fullVoxel=" << cfg.fullVoxelRadiusChunks
              << " lattice=" << cfg.densityLattice
              << " preload=" << cfg.preloadRadiusChunks
              << " streamBudget=" << cfg.streamBudgetPerTick
              << " uploadMB=" << cfg.gpuUploadBudgetMB
              << " texLodBias=" << cfg.chunkTextureLodBias << " lodBands={";
    for (size_t i = 0; i < cfg.lodBands.size(); ++i)
        std::cout << (i ? "," : "") << cfg.lodBands[i];
    std::cout << "} layers=";
    for (size_t i = 0; i < cfg.layers.size(); ++i)
        std::cout << (i ? "," : "") << cfg.layers[i].name << "("
                  << cfg.layers[i].maxDistanceChunks << ")";
    std::cout << std::endl;
    return cfg;
}

} // namespace game
