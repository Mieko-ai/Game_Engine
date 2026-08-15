#pragma once
#include <string>
#include <flecs.h>
#include <glm/vec3.hpp>
#include "loading/LoadTypes.h"

class CreateEntity {
public:
    // ── Neues Flecs-API ──────────────────────────────────────────────────────
    // Erstellt eine flecs::entity sofort, stellt Lade-Request in die Queue
    // und gibt das Handle zurück. Komponenten werden asynchron geladen.
    static flecs::entity load(flecs::world& world, const std::string& assetPath);
    static flecs::entity load(flecs::world &world, const std::string &assetPath, glm::vec3 position, std::string name);
    static void loadScene(flecs::world& world, const std::string& sceneFile);

    // ── Legacy-API ──────────────────────────────────────────────────────────
    // Für WorldBase_old / EcsDatenbank-basierte Welten.
    static void loadScene(const std::string& sceneFile);
    static void loadEntity_withStyleTag(Entity entity, const std::string& style_tag, glm::vec3 position);
    static void loadEntity_withStyleTag(Entity entity, const std::string& style_tag);
};
