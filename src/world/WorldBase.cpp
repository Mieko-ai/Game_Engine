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
        "assets/shaders/vertex_shader.glsl",
        "assets/shaders/fragment_shader.glsl"), loader(loader),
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
        instanceStagingBuffer.reserve(entities.size());
        // todo für viele instancen (entities) attribute einzeln senden bei chunks und welten mat4 vorbereiten

        instanceStagingBuffer.clear();

        for (ecs::Entity entity: entities) {
            //     glm::vec2 screenPos = getEntityScreenPosition(entity);
            //     std::cout << "Entity " << entity << " auf Bildschirm bei: "
            //             << screenPos.x << ", " << screenPos.y << std::endl;
            Instance3D s{};
            s.worldPosX = s.worldPosY = s.worldPosZ = 0.0f;

            // **sichere Defaults**
            s.scaleX = s.scaleY = s.scaleZ = 1.0f; // Einheitsskalierung
            s.quatX = 0.0f;
            s.quatY = 0.0f;
            s.quatZ = 0.0f; // Einheits-Quaternion
            s.quatW = 1.0f;
            s.tintR = 1.0f;
            s.tintG = 1.0f;
            s.tintB = 1.0f; // Weiß
            s.tintA = 1.0f; // **sichtbar**
            s.textureLayer = 0;

            // jetzt überschreiben, falls Komponenten vorhanden:
            if (world.transforms.has(entity)) {
                const auto &t = world.transforms.get(entity);
                s.worldPosX = t.position.x;
                s.worldPosY = t.position.y;
                s.worldPosZ = t.position.z;
                s.scaleX = t.scale.x;
                s.scaleY = t.scale.y;
                s.scaleZ = t.scale.z;
                s.quatX = t.rotation.x;
                s.quatY = t.rotation.y;
                s.quatZ = t.rotation.z;
                s.quatW = t.rotation.w;
            } else {
                continue; // ohne Transform nicht zeichnen
            }

            if (world.colors.has(entity)) {
                const auto &c = world.colors.get(entity).value;
                s.tintR = c.x;
                s.tintG = c.y;
                s.tintB = c.z;
                s.tintA = c.w;
            }
            instanceStagingBuffer.push_back(s);
        }


        glBindVertexArray(meshRef.vao);

        uploadInstances(meshRef.vboInstances,
                        instanceStagingBuffer.data(),
                        instanceStagingBuffer.size());

        if (!instanceStagingBuffer.empty()) {
            const GLenum indexType =
                meshRef.indexType == IndexType::U16 ? GL_UNSIGNED_SHORT : GL_UNSIGNED_INT;
            glDrawElementsInstanced(
                GL_TRIANGLES,
                meshRef.indexCount, // 6
                indexType,
                nullptr,
                static_cast<GLsizei>(instanceStagingBuffer.size())
            );
        }

        glBindVertexArray(0);
    }
}

glm::vec2 WorldBase::getEntityScreenPosition(Entity entity) {
    // Prüfen ob Entity existiert und Transform-Komponente hat
    if (!world.transforms.has(entity))
        return glm::vec2(-1.0f); // ungültig = unsichtbar

    const auto &transform = world.transforms.get(entity);

    // --- Schritt 1: viewProj vorbereiten ---
    glm::mat4 projection = window->getProjektion();
    glm::mat4 view = camera.GetViewMatrix();
    glm::mat4 viewProj = projection * view;

    // --- Schritt 2: Weltposition in Clip-Space umrechnen ---
    glm::vec4 clipPos = viewProj * glm::vec4(transform.position, 1.0f);

    // hinter der Kamera?
    if (clipPos.w <= 0.0f)
        return glm::vec2(-1.0f); // nicht sichtbar

    // --- Schritt 3: Perspektivische Division (Clip -> NDC) ---
    glm::vec3 ndc = glm::vec3(clipPos) / clipPos.w; // Bereich [-1..1]

    // --- Schritt 4: NDC -> Pixelkoordinaten ---
    int w = window->getWidth();
    int h = window->getHeight();

    float screenX = (ndc.x * 0.5f + 0.5f) * static_cast<float>(w);
    float screenY = (1.0f - (ndc.y * 0.5f + 0.5f)) * static_cast<float>(h); // Y flip

    // --- Schritt 5: Sichtbarkeitscheck ---
    if (ndc.x < -1.0f || ndc.x > 1.0f || ndc.y < -1.0f || ndc.y > 1.0f)
        return glm::vec2(-1.0f); // außerhalb des Bildschirms

    return glm::vec2(screenX, screenY);
}

void WorldBase::uploadInstances(GLuint vboInstances,
                                const Instance3D *instanceData,
                                size_t instanceCount) {
    const GLsizeiptr bytesNeeded = static_cast<GLsizeiptr>(instanceCount * sizeof(Instance3D));
    glBindBuffer(GL_ARRAY_BUFFER, vboInstances);

    GLint currentSize = 0;
    glGetBufferParameteriv(GL_ARRAY_BUFFER, GL_BUFFER_SIZE, &currentSize);

    if (bytesNeeded > currentSize) {
        // wachse mit Reserve (1.5x), verhindert häufiges Realloc
        GLsizeiptr newSize = bytesNeeded + bytesNeeded / 2;
        glBufferData(GL_ARRAY_BUFFER, newSize, nullptr, GL_STREAM_DRAW); // orphan/neu
    }

    if (bytesNeeded > 0) {
        glBufferSubData(GL_ARRAY_BUFFER, 0, bytesNeeded, instanceData);
    }
}
