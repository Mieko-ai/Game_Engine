//
// Created by Konstantin on 11.09.2025.
//

#include "../../include/world/Overworld.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <random>

#include "Resource Manager/CreateEntity.h"
#include "../../include/core/StyleParser.h"
#include "../../include/world/PhysicsStep.h"
#include "../../include/core/Camera.h"
#include "../../include/Resource Manager/MeshLibrary.h"
#include "glm/ext/matrix_clip_space.hpp"

using namespace ecs;

Overworld::Overworld(World_Entities &world, Loaderloop &loader,
                     Window *window) : WorldBase(world, loader,
                                                 window) {
    glm::vec3 pos = glm::vec3(0, 30, 0);


    auto newPlayer = world.entityManager.createEntity();
    LoadRequest req;
    req.position = pos;
    req.entityId = newPlayer;
    req.path = "assets/objekte/player.style";

    Entity_Loader enty_loader;
    GpuLoadRequest gpu = enty_loader.loadEntity(req, world);
    GpuWorldUpdate gpuUpdate = enty_loader.loadGpuEntity(gpu);
    enty_loader.applyGpuUpdate(gpuUpdate, world);

    player = newPlayer;
    world.rigidbodies.insert_or_assign(newPlayer, Rigidbody::Static());
    world.animation_states.insert_or_assign(newPlayer, AnimationStateComponent{"idle", 0});
    world.colors.insert(newPlayer, Color{glm::vec4(1.0f, .0f, .0f, 1.0f)});

    for (int i = 0; i < 100; ++i) {
        glm::vec2 bigRandPos = randomPositionAround(glm::vec3(0, 30, 0), 30.0f);
        glm::vec2 localRandPos = randomPositionAround(bigRandPos, 30.0f);
        glm::vec3 pos = glm::vec3(localRandPos.x, localRandPos.y, 0.f);

        auto newObj = world.entityManager.createEntity();
        LoadRequest req;
        req.position = pos;
        req.entityId = newObj;
        req.path = "assets/objekte/player.style";

        Entity_Loader loader;
        GpuLoadRequest gpu = loader.loadEntity(req, world);
        GpuWorldUpdate gpuUpdate = loader.loadGpuEntity(gpu);
        loader.applyGpuUpdate(gpuUpdate, world);

        world.rigidbodies.insert_or_assign(newObj, Rigidbody::Dynamic());
        world.animation_states.insert_or_assign(newObj, AnimationStateComponent{"idle", 0});
        world.colors.insert(newObj, Color{glm::vec4(1.0f, .0f, .0f, 1.0f)});
    }
}

void Overworld::update(float deltaTime) {
    // … Overworld-spezifische Updates
    auto worldWriteLock = world.lockForWrite();
    simulate(world, deltaTime);

    // std::cout << "Entities Number: " << entitiesCount << '\n';
    //  std::cout << "Aktuelle Anzahl erstellter Entities: " << world.entityManager.entityCount() << '\n';


    // Ganz oben in der Funktion (z.B. in Overworld::update(...) o.ä.)
    GLFWwindow *glfwWindow = window->getGLFWwindow(); // ggf. Funktionsnamen anpassen

    static bool wasSpawnKeyDownLastFrame = false;
    bool isSpawnKeyDownNow = (glfwGetKey(glfwWindow, GLFW_KEY_F) == GLFW_PRESS);

    // "Rising edge": nur wenn Taste *neu* gedrückt wird, nicht beim Halten
    bool spawnTriggeredThisFrame = isSpawnKeyDownNow && !wasSpawnKeyDownLastFrame;
    wasSpawnKeyDownLastFrame = isSpawnKeyDownNow;

    // Wenn keine Spawn-Taste gedrückt wurde -> sofort raus, nichts spawnen
    if (spawnTriggeredThisFrame) {
        for (int i = 0; i < 100; ++i) {
            std::cout << "F pressed" << std::endl;
            //hier entities laden

            glm::vec2 bigRandPos = randomPositionAround(world.transforms.get(player).position, 30.0f);
            glm::vec2 localRandPos = randomPositionAround(bigRandPos, 30.0f);
            glm::vec3 pos = glm::vec3(localRandPos.x, localRandPos.y, 0.f);


            LoadRequest req;
            req.entityId = world.entityManager.createEntity();
            req.position = pos;
            req.path = "assets/objekte/player.style";

            Entity_Loader loader;
            GpuLoadRequest request = loader.loadEntity(req, world);
            loaderloop_.requestGpuQueue_.push(request);
        }
    }

    spawnAccumulator += deltaTime;

    int spawnBudget = 0;
    if (forceMaxSpawnEnabled) {
        spawnBudget = maxSpawnsPerUpdate;
        spawnAccumulator = 0.0f;
    } else if (spawnAccumulator >= spawnIntervalSeconds) {
        const int intervalsElapsed = static_cast<int>(spawnAccumulator / spawnIntervalSeconds);
        spawnAccumulator -= intervalsElapsed * spawnIntervalSeconds;

        constexpr int kMaxCatchUpSpawns = 128;
        const int desiredBudget = intervalsElapsed * maxSpawnsPerUpdate;
        spawnBudget = std::min(desiredBudget, kMaxCatchUpSpawns);
    }
    spawnBudget = 0;

    for (int spawnedThisFrame = 0; spawnedThisFrame < spawnBudget && spawnedThisFrame < maxSpawnsPerUpdate; ++
         spawnedThisFrame) {
        if (player == kInvalidEntity) {
            break;
        }
        if (!loaderloop_.can_accept_request()) {
            continue;
        }
        if (!world.transforms.has(player)) {
            break;
        }

        glm::vec2 bigRandPos = randomPositionAround(world.transforms.get(player).position, 30.0f);
        glm::vec2 localRandPos = randomPositionAround(bigRandPos, 30.0f);
        glm::vec3 pos = glm::vec3(localRandPos.x, localRandPos.y, 0.f);


        LoadRequest req;
        req.entityId = world.entityManager.createEntity();
        req.position = pos;
        req.path = "assets/objekte/player.style";

        Entity_Loader loader;
        GpuLoadRequest request = loader.loadEntity(req, world);
        loaderloop_.requestGpuQueue_.push(request);
        /*

        if (!loaderloop_.enqueue_request(req)) {
            world.entityManager.destroyEntity(req.entityId);
            break;
        }
        */
    }
    worldWriteLock.unlock();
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
