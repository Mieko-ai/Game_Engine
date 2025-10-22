//
// Created by Konstantin on 03.09.2025.
//
#include "world/WorldBase.h"
#include "world/Chunk.h"
#include <iostream>

#include "core/Window.h"
#include "glm/fwd.hpp"
#include "../../include/Resource Manager/MeshLibrary.h"
#include "glm/ext/matrix_clip_space.hpp"


WorldBase::WorldBase(World_Entities &world, Entity_Loader &loader, Window *window) : world(world), shader(
        "C:/Users/Konstantin/Documents/CLion/Game_Enviroment/assets/shaders/vertex_shader.glsl",
        "C:/Users/Konstantin/Documents/CLion/Game_Enviroment/assets/shaders/fragment_shader.glsl"), loader(loader),
    window(window) {
    // Konstruktor: UpdateLoop bekommt Callback
    glEnable(GL_DEPTH_TEST); // einmalig
    camera = Camera(glm::vec3(0, 20, 100));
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

    // daten im ecs richtig einbinden
    auto freshlyReady = loader.take_ready_cpu();
    if (!freshlyReady.empty()) {
        for (const auto &data: freshlyReady) {
            Entity id = data.entityId;
            std::cout << "ID: " << data.entityId << std::endl;
            world.names.emplace(id, Name{data.loadedResources.name});
            world.colors.emplace(id, Color{data.loadedResources.color});
            world.useTextures.emplace(id, UseTexture{data.loadedResources.useTexture});
            Transformation transformation = {
                data.position, data.loadedResources.rotation, data.loadedResources.scale
            };
            world.transforms.emplace(id, transformation);
            world.colliders.emplace(id, data.loadedCollider);
            world.rigidbodies.emplace(id, data.loadedRigidbody);

            world.addForce(id, glm::vec3(1000.0f, 0.0f, 1000.0f));

            GpuLoadRequest request;
            request.entityId = id;
            request.path = data.loadedResources.meshname;

            loader.requestGpuQueue_.push(request);
        }
        freshlyReady.clear();
    }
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
    // noch ist das ein frame aber view und proj muss 1 pro frame berechnet werden und zum passenden shader zugewiesen werden


    glm::mat4 projection = window->getProjektion();

    // pass projection matrix to shader (note that in this case it could change every frame)

    // camera/view transformation
    glm::mat4 view = camera.GetViewMatrix();
    glm::mat4 viewProj = projection * view;

    shader.setMat4("uViewProj", viewProj);
    shader.setBool("uUseTexture", false);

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
    //    const auto& drawEntities = world.mesh_key.entities(); // dichte Liste

    // Besser: API von MeshLibrary liefert const-Referenz auf internen Container
    const std::vector<Mesh> &allMeshes = MeshLibrary::getMeshes(); // getMeshes statt getMesh()

    for (MeshID meshID = 0; meshID < static_cast<uint32_t>(allMeshes.size()); ++meshID) {
        const Mesh &meshRef = allMeshes[meshID]; // keine Kopie von VAO/VBO/EBO
        const Mesh_key needle{meshID};

        // Erwartet uint32_t → passt jetzt exakt
        std::vector<Entity> entities = world.mesh_key.getAllEntitiesEqualTo(needle);
        std::vector<Instance3D> instanceStagingBuffer;

        instanceStagingBuffer.clear();

        for (ecs::Entity entity: entities) {Instance3D s{};
            s.worldPosX = s.worldPosY = s.worldPosZ = 0.0f;

            // **sichere Defaults**
            s.scaleX = s.scaleY = s.scaleZ = 1.0f;          // Einheitsskalierung
            s.quatX = 0.0f; s.quatY = 0.0f; s.quatZ = 0.0f;  // Einheits-Quaternion
            s.quatW = 1.0f;
            s.tintR = 1.0f; s.tintG = 1.0f; s.tintB = 1.0f;  // Weiß
            s.tintA = 1.0f;                                   // **sichtbar**
            s.textureLayer = 0;

            // jetzt überschreiben, falls Komponenten vorhanden:
            if (world.transforms.has(entity)) {
                const auto &t = world.transforms.get(entity);
                s.worldPosX = t.position.x; s.worldPosY = t.position.y; s.worldPosZ = t.position.z;
                s.scaleX    = t.scale.x;    s.scaleY    = t.scale.y;    s.scaleZ    = t.scale.z;
                s.quatX     = t.rotation.x; s.quatY     = t.rotation.y; s.quatZ     = t.rotation.z; s.quatW = t.rotation.w;
            } else {
                continue; // ohne Transform nicht zeichnen
            }

            if (world.colors.has(entity)) {
                const auto &c = world.colors.get(entity).value;
                s.tintR = c.x; s.tintG = c.y; s.tintB = c.z; s.tintA = c.w;
            }
        }


        const GLsizeiptr byteSize = static_cast<GLsizeiptr>(instanceStagingBuffer.size() * sizeof(Instance3D));

        glBindBuffer(GL_ARRAY_BUFFER, meshRef.vboInstances);
        // einfacher, robuster Weg (für sehr große Last: persistent mapping/Ringbuffer nutzen)
        glBufferSubData(GL_ARRAY_BUFFER, 0, byteSize, instanceStagingBuffer.data());

    //    glActiveTexture(GL_TEXTURE0);
    //    glBindTexture(GL_TEXTURE_2D_ARRAY, textureArrayHandle);
        glBindVertexArray(meshRef.vao);
        if (instanceStagingBuffer.empty()) continue;
        glDrawElementsInstanced(GL_TRIANGLES, meshRef.indexCount, GL_UNSIGNED_SHORT,0 , (GLsizei)instanceStagingBuffer.size());
        glBindVertexArray(0);
    }
}

// Deine CPU-Sammelliste pro Frame

