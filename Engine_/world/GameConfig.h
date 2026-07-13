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
    int renderDistanceChunks  = 100;
    int fullVoxelRadiusChunks = 24;
    // Obergrenzen der LOD-Bänder 0/1/3/4/5 (dahinter LOD 6) — desiredLodForDistance.
    std::array<int, 5> lodBands{2, 5, 9, 15, 21};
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
              << " fullVoxel=" << cfg.fullVoxelRadiusChunks << " lodBands={";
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
