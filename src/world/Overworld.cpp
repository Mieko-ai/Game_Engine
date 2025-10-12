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

Overworld::Overworld(WorldEntitie &world, EntityData &entity_data, EntityManager &entity_manager,
                     Window *window) : WorldBase(world, entity_data, entity_manager,
                                                 window) {

    player = createEntityOverworld("player", glm::vec3(0, 30, 0));
    EntityDataID *structPlayerData = world.entityDataID.try_get(player, "5");
    DataID playerDataID = structPlayerData->value;
    std::cout << "player: EntityID, " << player << ", DataID: " << playerDataID << std::endl;
    world.colors.set(player).value = glm::vec4(1.0f, 0.0f, 0.0f, 1.0f);

    // Form aus SharedPool holen (dedupliziert automatisch)
    ShapeKey box;
    box.type = ShapeKey::Type::Box;
    box.params = glm::vec3(0.5f); // halfExtents

    entity_data.colliders.emplace(playerDataID, Collider{box, glm::vec3(0)});
    entity_data.rigidbodies.emplace(playerDataID, Rigidbody::Dynamic(.0f));

    //    entity_data.rigidbodies.insert_or_assign(playerDataID).mass = 0;
    // world.rigidbodies.set(player).mass = 1.0f;

    //  std::cout << "masse: " << entity_data.rigidbodies.get(playerDataID).mass << std::endl;
 //   updateLoop = std::make_unique<Gameloop>(this);
 //   updateLoop->start();

}

void Overworld::update(float deltaTime) {
    //   WorldBase::update(deltaTime); // Basislogik
    // … Overworld-spezifische Updates
    simulate(world, entity_data, deltaTime);

    // std::cout << "Entities Number: " << entitiesCount << '\n';
    std::cout << "Aktuelle Anzahl erstellter Entities: " << entity_manager.entityCount()
            << '\n';
    if (true) {
         glm::vec2 BigrandPos = randomPositionAround(world.transforms.try_get(player, "16")->position, 30.0f);
    //    glm::vec2 BigrandPos = glm::vec2(0, 0);
        for (int i = 0; i < 10; ++i) {
            //        std::cout << "1.0%" << std::endl;
            glm::vec2 localRandPos = randomPositionAround(BigrandPos, 30.0f);
            glm::vec3 pos = glm::vec3(localRandPos.x, localRandPos.y, 0.f);
            Entity entity = createEntityOverworld("player", pos);
            EntityDataID *structEntityData = world.entityDataID.try_get(entity, "6");
            DataID entityDataID = structEntityData->value;
            // Form aus SharedPool holen (dedupliziert automatisch)
            ShapeKey box;
            box.type = ShapeKey::Type::Box;
            box.params = glm::vec3(0.5f); // halfExtents

            entity_data.colliders.emplace(entityDataID, Collider{box, glm::vec3(0)});
            entity_data.rigidbodies.emplace(entityDataID, Rigidbody::Dynamic(1.0f));

            entity_data.addForce(entityDataID, glm::vec3(1000.0f, 0.0f, 1000.0f));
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


int Overworld::createEntityOverworld(std::string name, glm::vec3 position) {
    int id = 0;

    try {
        id = CreateEntity::createEntityFromStyle(world, entity_data, entity_manager, "C:/Users/Konstantin/Documents/CLion/Game_Enviroment/assets/objekte/", name);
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
