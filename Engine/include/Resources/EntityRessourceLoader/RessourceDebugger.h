#pragma once
#include <string>
#include <unordered_map>
#include <iostream>
#include <iomanip>
#include <algorithm>

// ─────────────────────────────────────────────────────────────────────────────
//  ResourceDebugger
//  Zählt wie oft jede Ressource geladen wird.
//  Nur aktiv wenn RESOURCE_DEBUG definiert ist.
//
//  Verwendung:
//    ResourceDebugger::record(ResourceKind::Style, "assets/wall.style");
//    ResourceDebugger::printSummary();
// ─────────────────────────────────────────────────────────────────────────────

enum class ResourceKind {
    Option,
    Style,
    Scene,
    Entity,   // Entities innerhalb einer Scene
};

class ResourceDebugger {
public:

    static void record(ResourceKind kind, const std::string& identifier) {
#ifdef RESOURCE_DEBUG
        auto& counter = get().m_counts[kind];
        counter[identifier]++;
#endif
    }

    static void printSummary() {
#ifdef RESOURCE_DEBUG
        auto& self = get();

        std::cout << "\n╔══════════════════════════════════════════════════╗\n";
        std::cout <<   "║         ResourceDebugger – Load Summary          ║\n";
        std::cout <<   "╚══════════════════════════════════════════════════╝\n";

        printSection("Options  (.option)", self.m_counts[ResourceKind::Option]);
        printSection("Styles   (.style) ", self.m_counts[ResourceKind::Style]);
        printSection("Scenes   (.scene) ", self.m_counts[ResourceKind::Scene]);
        printSection("Entities (scene)  ", self.m_counts[ResourceKind::Entity]);

        std::cout << "────────────────────────────────────────────────────\n\n";
#endif
    }

    static void reset() {
#ifdef RESOURCE_DEBUG
        get().m_counts.clear();
#endif
    }

private:
    // Sortiert nach Häufigkeit absteigend
    static void printSection(const std::string& label,
                             const std::unordered_map<std::string, int>& map) {
        if (map.empty()) return;

        std::cout << "\n  ▸ " << label << "\n";

        // In vector kopieren und sortieren
        std::vector<std::pair<std::string, int>> entries(map.begin(), map.end());
        std::sort(entries.begin(), entries.end(),
                  [](const auto& a, const auto& b) { return b.second < a.second; });

        for (const auto& [path, count] : entries) {
            std::string flag = (count > 1) ? "  ⚠ DUPLIKAT" : "";
            std::cout << "    [" << std::setw(3) << count << "x]  "
                      << path << flag << "\n";
        }
    }

    static ResourceDebugger& get() {
        static ResourceDebugger instance;
        return instance;
    }

    std::unordered_map<ResourceKind, std::unordered_map<std::string, int>> m_counts;
};