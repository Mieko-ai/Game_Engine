//
// Created by Konstantin on 03.09.2025.
//
#include "world/WorldBase.h"
#include "world/Chunk.h"
#include <iostream>

#include "core/Window.h"
#include "ecs/EntityData.h"
#include "glm/fwd.hpp"
#include "ecs/MeshLibrary.h"
#include "glm/ext/matrix_clip_space.hpp"


WorldBase::WorldBase(WorldEntitie &world, EntityData& entity_data, EntityManager &entity_manager, Window *window) : world(world), shader(
        "C:/Users/Konstantin/Documents/CLion/Game_Enviroment/assets/shaders/vertex_shader.glsl",
        "C:/Users/Konstantin/Documents/CLion/Game_Enviroment/assets/shaders/fragment_shader.glsl"), window(window), entity_data(entity_data), entity_manager(entity_manager) {
    // Konstruktor: UpdateLoop bekommt Callback
    glEnable(GL_DEPTH_TEST); // einmalig
    camera = Camera(glm::vec3(0, 20, 80));
    updateLoop = std::make_unique<Gameloop>(this);
    updateLoop->start();
}

WorldBase::~WorldBase() {
    // Update-Loop sicher stoppen, bevor Daten zerstört werden
    if (updateLoop) {
        updateLoop->stop();
        updateLoop.reset();
    }
    for (auto &pair: chunks) {
        delete pair.second;
    }
    chunks.clear();
}


void WorldBase::update(float deltaTime) {
}

void WorldBase::physik(float delta_time, Entity entity) {
}


Chunk *WorldBase::getChunk(int cx, int cz) {
    auto key = std::make_pair(cx, cz);
    auto it = chunks.find(key);
    if (it != chunks.end()) {
        return it->second;
    }
    return nullptr;
}

void WorldBase::loadChunk(int cx, int cz) {
    auto key = std::make_pair(cx, cz);
    if (chunks.find(key) == chunks.end()) {
        chunks[key] = new Chunk(cx, cz);
        std::cout << "Chunk geladen: (" << cx << ", " << cz << ")\n";
    }
}

void WorldBase::renderChunks() {
    for (auto &pair: chunks) {
        pair.second->buildMesh();
    }
}

void WorldBase::renderAllEntities() {
    shader.use();


    const glm::mat4 projection = window->getProjektion();


    shader.setMat4("projection", projection);
    // pass projection matrix to shader (note that in this case it could change every frame)

    //   projection =glm::ortho(0.0f, 600.0f, 0.0f, 600.0f, 0.1f, 100.0f);

    shader.setMat4("projection", projection); //Todo projektion anpassen an fenster größe

    // camera/view transformation
    glm::mat4 view = camera.GetViewMatrix();

    /*Todo
     *
     *shader.setMat4("projection", projection); rufst du doppelt auf – nicht kritisch, nur redundant.

    Logging im Hotpath (std::cout << "ture") bremst massiv, ist aber kein Crashgrund.

    Wenn du anderswo per new Chunk aggressiv allokierst und Meshes pro Chunk/Frame neu
    baust, kann dir VRAM/Host-RAM ausgehen
      – eher Freeze als sofortiger Crash, aber im Auge behalten.
     *
     *
     */
    shader.setMat4("view", view);
    const auto& drawEntities = world.meshHandles.entities(); // dichte Liste
    for (Entity entity : drawEntities) {
        // wenn nicht wieder in Worldbase Enemie zu vector machen
        if (!world.meshHandles.has(entity)) {
            std::cout << "ture" << std::endl;
            continue; // nichts zu zeichnen
        }

        auto* handle = world.meshHandles.try_get(entity);
        if (!handle || handle->value == kInvalidHandle) continue;

        auto* meshKey = world.meshPool.try_get(handle->value);
        if (!meshKey) continue;

        const Mesh& mesh = MeshLibrary::getOrCreateID(meshKey->filePath);


        glm::mat4 model = glm::mat4(1.0f); // make sure to initialize matrix to identity matrix first

        //       glm::vec3 scale = world.transforms.get(entity).scale;

        glm::vec3 position = glm::vec3(0.0f);
        glm::vec3 rotation = glm::vec3(0.0f);
        glm::vec3 scale = glm::vec3(1.0f);
        if (world.transforms.has(entity)) {
            position = world.transforms.get(entity).position;
            rotation = world.transforms.get(entity).rotation;
            scale = world.transforms.get(entity).scale;
        }

        model = glm::translate(model, position);
        model = glm::scale(model, scale);
        //model = glm::rotate(model, glm::radians(60.0f), glm::vec3(0.0f, 0.0f, 1.0f));
        shader.setMat4("model", model);

        if (world.colors.has(entity)) {
            shader.setVec4("baseColor", world.colors.get(entity).value);
            // Angenommen: world.colors.get(entity).value ist ein const char*
            //    printf("hi %d\n", world.colors.get(entity).value);
        }
        if (world.useTextures.has(entity)) {
            shader.setInt("useTexture", world.useTextures.get(entity).value);
        }

        glBindVertexArray(mesh.vao);
        glDisable(GL_CULL_FACE); // erstmal aus, um Flackern/Verschwinden zu vermeiden


        glDrawElements(GL_TRIANGLES, mesh.indexCount, GL_UNSIGNED_INT, nullptr);
    }
}
