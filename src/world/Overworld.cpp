//
// Created by Konstantin on 11.09.2025.
//

#include "../../include/world/Overworld.h"

#include <fstream>
#include <iostream>
#include <random>

#include "Resource Manager/CreateEntity.h"
#include "../../include/core/StyleParser.h"
#include "../../include/world/PhysicsStep.h"
#include "../../include/core/Camera.h"
#include "../../include/core/Camera.h"
#include "../../include/Resource Manager/MeshLibrary.h"
#include "glm/ext/matrix_clip_space.hpp"

using namespace ecs;

Overworld::Overworld(World_Entities &world, Entity_Loader &loader,
                     Window *window) : WorldBase(world, loader,
                                                 window) {
    glm::vec3 pos = glm::vec3(0, 30, 0);
    player = world.entityManager.createEntity();
    world.colors.emplace(player, Color{glm::vec4(1.0f, 0.0f, 0.0f, 1.0f)});
    world.rigidbodies.emplace(player, Rigidbody::Static());
    LoadRequest req;
    req.position = pos;
    req.entityId = player;
    req.path = "C:/Users/Konstantin/Documents/CLion/Game_Enviroment/assets/objekte/player";
    loader.enqueue_request(req);


    for (int i = 0; i < 10; ++i) {
        //  std::cout << "[Update] Request gestellt" << std::endl;

        if (!world.transforms.has(player)) { continue; }
        glm::vec2 BigrandPos = randomPositionAround(world.transforms.try_get(1, "16")->position, 30.0f);
        glm::vec2 localRandPos = randomPositionAround(BigrandPos, 30.0f);
        glm::vec3 pos = glm::vec3(localRandPos.x, localRandPos.y, 0.f);

        LoadRequest req;
        req.entityId = world.entityManager.createEntity();
        world.colors.emplace(req.entityId, Color{glm::vec4(0.0f, 1.0f, 0.0f, 1.0f)});
        req.position = pos;
        req.path = "C:/Users/Konstantin/Documents/CLion/Game_Enviroment/assets/objekte/player";
        loader.enqueue_request(req);
    }
}

int Overworld::createEntityOverworld(std::string name, glm::vec3 position) {
    int id = 0;

    try {
        //   id = CreateEntity::createEntityFromStyle(world, "C:/Users/Konstantin/Documents/CLion/Game_Enviroment/assets/objekte/", name);
    } catch (const std::exception &e) {
        std::cerr << "Fehler beim Erstellen der Entity: " << e.what() << '\n';
    }

    if (id < 0) return -1;

    if (world.transforms.has(id)) {
        // Entity existiert nicht
        world.transforms.get(id).position = position;
    } else {
        world.transforms.set(id).position = position;
    }
    return id;
}

void Overworld::update(float deltaTime) {
    // … Overworld-spezifische Updates
    simulate(world, deltaTime);

    // std::cout << "Entities Number: " << entitiesCount << '\n';
    //  std::cout << "Aktuelle Anzahl erstellter Entities: " << world.entityManager.entityCount() << '\n';

    if (false) {
        for (int i = 0; i < 10; ++i) {
            //  std::cout << "[Update] Request gestellt" << std::endl;

            if (!world.transforms.has(player)) { continue; }
            glm::vec2 BigrandPos = randomPositionAround(world.transforms.try_get(player, "16")->position, 30.0f);
            glm::vec2 localRandPos = randomPositionAround(BigrandPos, 30.0f);
            glm::vec3 pos = glm::vec3(localRandPos.x, localRandPos.y, 0.f);

            LoadRequest req;
            req.entityId = world.entityManager.createEntity();
            world.colors.emplace(req.entityId, Color{glm::vec4(0.0f, 1.0f, 0.0f, 1.0f)});
            req.position = pos;
            req.path = "C:/Users/Konstantin/Documents/CLion/Game_Enviroment/assets/objekte/player";
            loader.enqueue_request(req);
        }
    }
    WorldBase::update(deltaTime); // Basislogik a.k.a Entities einspeichern
}


bool Overworld::rollVeryRareEvent() {
    static std::mt19937 rng(std::random_device{}());
    std::uniform_real_distribution<double> dist(0.0, 1.0);

    return dist(rng) <= 0.02; // 1 %
}

glm::vec2 Overworld::randomPositionAround(const glm::vec2 &center, float radius) {
    static std::mt19937 rng(std::random_device{}()); // einmal initialisieren
    std::uniform_real_distribution<float> angleDist(0.0f, 2.0f * M_PI);
    std::uniform_real_distribution<float> radiusDist(0.0f, radius);

    float angle = angleDist(rng);
    float r = radiusDist(rng);

    return glm::vec2{
        center.x + std::cos(angle) * r,
        center.y + std::sin(angle) * r
    };
}


// Beispiel: Objekt aus Style-Datei bauen
int createEntityFromStyle(World_Entities &world, const std::string &stylePath) {
    StyleMap st = StyleParser::parseFile(stylePath);

    // Entity anlegen
    int id = world.entityManager.createEntity();


    // Mesh wählen
    if (auto meshName = StyleParser::get<std::string>(st, "mesh")) {
    }

    // Größe/Scale
    if (auto sizeF = StyleParser::get<float>(st, "size")) {
    } else if (auto sizeI = StyleParser::get<int>(st, "size")) {
    }

    // Material/Farbe
    if (auto col = StyleParser::get<ColorRGBA8>(st, "color")) {
    }

    // Optional: Name/Flags
    if (auto n = StyleParser::get<std::string>(st, "name")) {
    }
    if (auto dbl = StyleParser::get<bool>(st, "doubleSided")) {
    }
    if (auto opF = StyleParser::get<float>(st, "opacity")) {
    }

    return id;
}

void Overworld::loadWorld() {
    // ... implementieren ...
}

Overworld::~Overworld() = default;
