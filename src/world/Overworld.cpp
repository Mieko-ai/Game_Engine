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

Overworld::Overworld(World_Entities &world, Entity_Loader& loader,
                     Window *window) : WorldBase(world, loader,
                                                 window) {

    player = createEntityOverworld("player", glm::vec3(0, 30, 0));
    std::cout << "player: EntityID, " << player << std::endl;
    world.colors.set(player).value = glm::vec4(1.0f, 0.0f, 0.0f, 1.0f);

    // Form aus SharedPool holen (dedupliziert automatisch)
    ShapeKey box;
    box.type = ShapeKey::Type::Box;
    box.params = glm::vec3(0.5f); // halfExtents

    world.colliders.emplace(player, Collider{box, glm::vec3(0)});
    world.rigidbodies.emplace(player, Rigidbody::Static());

    //    entity_data.rigidbodies.insert_or_assign(playerDataID).mass = 0;
    // world.rigidbodies.set(player).mass = 1.0f;

    //  std::cout << "masse: " << entity_data.rigidbodies.get(playerDataID).mass << std::endl;
 //   updateLoop = std::make_unique<Gameloop>(this);
 //   updateLoop->start();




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
         glm::vec2 BigrandPos = randomPositionAround(world.transforms.try_get(player, "16")->position, 30.0f);
    //    glm::vec2 BigrandPos = glm::vec2(0, 0);
        for (int i = 0; i < 10; ++i) {
            //        std::cout << "1.0%" << std::endl;
            glm::vec2 localRandPos = randomPositionAround(BigrandPos, 30.0f);
            glm::vec3 pos = glm::vec3(localRandPos.x, localRandPos.y, 0.f);
            Entity entity = createEntityOverworld("player", pos);
            // Form aus SharedPool holen (dedupliziert automatisch)
            ShapeKey box;
            box.type = ShapeKey::Type::Box;
            box.params = glm::vec3(0.5f); // halfExtents

            world.colliders.emplace(entity, Collider{box, glm::vec3(0)});
            world.rigidbodies.emplace(entity, Rigidbody::Dynamic(1.0f));

            world.addForce(entity, glm::vec3(1000.0f, 0.0f, 1000.0f));
        }
    }

    for (int i = 0; i < 10; ++i) {

  //  std::cout << "[Update] Request gestellt" << std::endl;
    glm::vec2 BigrandPos = randomPositionAround(world.transforms.try_get(player, "16")->position, 30.0f);
    glm::vec2 localRandPos = randomPositionAround(BigrandPos, 30.0f);
    glm::vec3 pos = glm::vec3(localRandPos.x, localRandPos.y, 0.f);

    LoadRequest req;
    req.entityId = world.entityManager.createEntity();
    req.position = pos;
    req.path = "C:/Users/Konstantin/Documents/CLion/Game_Enviroment/assets/objekte/player";
    loader.enqueue_request(req);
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
