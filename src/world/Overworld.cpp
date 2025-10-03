//
// Created by Konstantin on 11.09.2025.
//

#include "../../include/world/Overworld.h"

#include <fstream>
#include <iostream>
#include <random>

#include "boxen/CreateEntity.h"
#include "boxen/StyleParser.h"
#include "core/PhysicsStep.h"
#include "ecs/Camera.h"
#include "ecs/Camera.h"
#include "ecs/MeshLibrary.h"
#include "glm/ext/matrix_clip_space.hpp"

using namespace ecs;

Overworld::Overworld(WorldEntitie &world, EntityManager &entity_manager, Window *window) : WorldBase(world, entity_manager,
        window),
    Overworld_entity_manager(entity_manager) {
    player = createEntityTypeQuad(Overworld_entity_manager, "player", glm::vec3(0, 30, 0));

    world.rigidbodies.set(player).mass = 0;
    world.colors.set(player).value = glm::vec4(1.0f, 0.0f, 0.0f, 1.0f);

    // Form aus SharedPool holen (dedupliziert automatisch)
    ShapeKey box;
    box.type = ShapeKey::Type::Box;
    box.params = glm::vec3(0.5f); // halfExtents
    Handle shapeH = world.shapePool.acquire(box);

    world.colliders.emplace(player, Collider{shapeH, glm::vec3(0)});
    world.rigidbodies.emplace(player, Rigidbody::Dynamic(1.0f));

    // world.rigidbodies.set(player).mass = 1.0f;

    std::cout << "masse: " << world.rigidbodies.get(player).mass << std::endl;
    updateLoop = std::make_unique<Gameloop>(this);
    updateLoop->start();
}

void Overworld::update(float deltaTime) {
 //   WorldBase::update(deltaTime); // Basislogik
    // … Overworld-spezifische Updates

    simulate(world, deltaTime);
   // std::cout << "Entities Number: " << entitiesCount << '\n';
    std::cout << "Aktuelle Anzahl erstellter Entities: "
              << Overworld_entity_manager.entityCount()
              << '\n';
    if (true) {
        glm::vec2 BigrandPos = randomPositionAround(world.transforms.get(player).position, 30.0f);

        for (int i = 0; i < 10; ++i) {
            //        std::cout << "1.0%" << std::endl;
            glm::vec2 localRandPos = randomPositionAround(BigrandPos, 30.0f);
            glm::vec3 pos = glm::vec3(localRandPos.x, localRandPos.y, 0.f);
            int entity = createEntityTypeQuad(Overworld_entity_manager, "player", pos);

            // Form aus SharedPool holen (dedupliziert automatisch)
            ShapeKey box;
            box.type = ShapeKey::Type::Box;
            box.params = glm::vec3(0.5f); // halfExtents
            Handle shapeH = world.shapePool.acquire(box);

            world.colliders.emplace(entity, Collider{shapeH, glm::vec3(0)});
            world.rigidbodies.emplace(entity, Rigidbody::Dynamic(1.0f));

            world.rigidbodies.set(entity).mass = 1.0f;
            world.addForce(entity, glm::vec3(1000.0f, 0.0f, 1000.0f));
        }
    }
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


int Overworld::createEntityTypeQuad(EntityManager &entity_manager, std::string name, glm::vec3 position) {
    int id = -1;
    try {
        id = CreateEntity::createEntityFromStyle(world, entity_manager,
                                                 "C:/Users/Konstantin/Documents/CLion/Game_Enviroment/assets/objekte/" +
                                                 name);
    } catch (const std::exception &e) {
        std::cerr << "Fehler beim Erstellen der Entity: " << e.what() << '\n';
    }

    if (id < 0) return -1;

    world.transforms.try_get(id)->position = position;

    entities++; // entity einspeichern

    return id;
}


// Beispiel: Objekt aus Style-Datei bauen
int createEntityFromStyle(WorldEntitie &world, EntityManager &em, const std::string &stylePath) {
    StyleMap st = StyleParser::parseFile(stylePath);

    // Entity anlegen
    int id = em.createEntity();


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
