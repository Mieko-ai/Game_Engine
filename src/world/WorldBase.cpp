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


ThreadSafeQueue<ecs::Animation_to_GPU> animationLayer_to_GPU_Entity;


WorldBase::WorldBase(World_Entities &world, Entity_Loader &loader, Window *window) : world(world), shader(
        "assets/shaders/vertex_shader.glsl",
        "assets/shaders/fragment_shader.glsl"), loader(loader),
    window(window) {
    // Konstruktor: UpdateLoop bekommt Callback
    glEnable(GL_DEPTH_TEST); // einmalig
    camera = Camera(glm::vec3(0, 20, 80));
    updateLoop = std::make_unique<Gameloop>(this);
    updateLoop->start();

}

void WorldBase::stop() {
    updateLoop->stop();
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

    if (world.entityManager.entityCount() % 100  == 1) {
        std::cout << "Entity-Count: " << world.entityManager.entityCount() << "\n";
    }

    // daten im ecs richtig einbinden
    loader.take_ready_cpu(readyCpuResults_);
    if (!readyCpuResults_.empty()) {
        for (const auto &data: readyCpuResults_) {
            Entity id = data.entityId;
            //         std::cout << "ID: " << data.entityId << std::endl;
            world.names.emplace(id, Name{data.loadedResources.name});
            world.colors.emplace(id, Color{data.loadedResources.color});
            world.useTextures.emplace(id, UseTexture{data.loadedResources.useTexture});
            Transformation transformation = {
                data.position, data.loadedResources.rotation, data.loadedResources.scale
            };
            world.transforms.emplace(id, transformation);
            world.colliders.emplace(id, data.loadedCollider);
            world.rigidbodies.emplace(id, data.loadedRigidbody);

         //   world.addForce(id, glm::vec3(1000.0f, 0.0f, 1000.0f));

            //         std::cout << "Texture Handle: " << data.loadedResources.texture_handle << "\n";
            GpuLoadRequest request;
            request.entityId = id;
            request.texture_handle = data.loadedResources.texture_handle;
            request.mesh_path = data.loadedResources.meshname;
            request.animation_set = data.loadedResources.animationSet;

            loader.requestGpuQueue_.push(request);
        }
    }

    readyCpuResults_.clear();

    updateAllAnimations(deltaTime);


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

// Helfer: baut aus einer Entity ein Instance3D und hängt es an instanceBuffer an.
// Gibt false zurück, wenn Entity nicht zeichnen soll (z.B. keine Transform)
bool WorldBase::buildInstanceForEntity(
    ecs::Entity entity,
    Instance3D &outInstance,
    const World_Entities &world
) {
    // Default-Werte setzen, damit nichts uninitialisiert ist
    Instance3D instanceData{};
    instanceData.worldPosX = 0.0f;
    instanceData.worldPosY = 0.0f;
    instanceData.worldPosZ = 0.0f;

    instanceData.scaleX = 1.0f;
    instanceData.scaleY = 1.0f;
    instanceData.scaleZ = 1.0f;

    // Einheitsrotation als Quaternion
    instanceData.quatX = 0.0f;
    instanceData.quatY = 0.0f;
    instanceData.quatZ = 0.0f;
    instanceData.quatW = 1.0f;

    // Standardfarbe: Weiß, voll sichtbar
    instanceData.tintR = 1.0f;
    instanceData.tintG = 1.0f;
    instanceData.tintB = 1.0f;
    instanceData.tintA = 1.0f;

    instanceData.textureLayer = 0;
    instanceData.useTexture = 0;

    instanceData._padding0 = 0.0f;
    instanceData._padding1 = 0.0f;
    // ggf. _padding2 falls du hast

    // Transform ist Pflicht. Ohne Transform wird nicht gezeichnet.
    if (!world.transforms.has(entity)) {
        return false;
    }

    const auto &transformComponent = world.transforms.get(entity);
    instanceData.worldPosX = transformComponent.position.x;
    instanceData.worldPosY = transformComponent.position.y;
    instanceData.worldPosZ = transformComponent.position.z;


    instanceData.scaleX = transformComponent.scale.x;
    instanceData.scaleY = transformComponent.scale.y;
    instanceData.scaleZ = transformComponent.scale.z;
    //    std::cout << "ScaleX: " << instanceData.scaleX << " ScaleY: " << instanceData.scaleY << " ScaleZ: " << instanceData.scaleZ << "\n";
    instanceData.quatX = transformComponent.rotation.x;
    instanceData.quatY = transformComponent.rotation.y;
    instanceData.quatZ = transformComponent.rotation.z;
    instanceData.quatW = transformComponent.rotation.w;

    // Farbe ist optional
    if (world.colors.has(entity)) {
        const auto &colorComponent = world.colors.get(entity).value;
        instanceData.tintR = colorComponent.x;
        instanceData.tintG = colorComponent.y;
        instanceData.tintB = colorComponent.z;
        instanceData.tintA = colorComponent.w;
    }

    if (world.textures.has(entity)) {
        instanceData.textureLayer = world.textures.get(entity).layerFromBase + world.textures.get(entity).baseLayer;
    }
    // useTexture Flag + textureLayer werden später gesetzt (außen),
    // weil das von der aktuellen Render-Pass-Logik abhängt.
    outInstance = instanceData;
    return true;
}


// Helfer: macht Upload + Draw für eine fertige Liste Instanzen
void WorldBase::drawBatch(
    const Mesh &meshRef,
    const std::vector<Instance3D> &instanceBuffer
) {
    if (instanceBuffer.empty()) return;

    glBindVertexArray(meshRef.vao);

    uploadInstances(
        meshRef.vboInstances,
        instanceBuffer.data(),
        instanceBuffer.size()
    );

    glDrawElementsInstanced(
        GL_TRIANGLES,
        meshRef.indexCount,
        GL_UNSIGNED_SHORT,
        nullptr,
        static_cast<GLsizei>(instanceBuffer.size())
    );

    glBindVertexArray(0);
}


void WorldBase::updateAllAnimations(double deltaTime) {
    const auto animation_entities = world.animation_states.entities();

    int layerfromBase;
    for (Entity entity: animation_entities) {
        if (world.animations.has(entity)) {
            auto &animationSet = world.animations.get(entity);
            auto &currentCLip = animationSet.clips[world.animation_states.get(entity).currentClipName];
            //   double currentTime = world.animation_states.get(entity).currentTime;
            double fps = currentCLip.framesPerSecond;
            int frameCount = currentCLip.frameCount;
            int startFrameIndex = currentCLip.startFrameIndex;
            int localFrameIndex = int(glfwGetTime() * fps) % frameCount;
            layerfromBase = startFrameIndex + localFrameIndex;

            animationLayer_to_GPU_Entity.push(Animation_to_GPU{entity, layerfromBase});


        }
    }
}

void WorldBase::getllAnimationLayer() {
    animationLayer_to_GPU_Entity.drain_into(animationUpdates_);
    for (auto &u: animationUpdates_) {
        TextureComponent newTexComp{};

        if (world.textures.has(u.entity)) {
            newTexComp = world.textures.get(u.entity); // copy
        } else {
            // Entity hatte bisher keine TextureComponent -> dann kriegt sie jetzt eine
            // (sonst wird sie später eh nicht gerendert mit Textur)
            continue; // oder Component neu anlegen, je nach Design
        }

        newTexComp.layerFromBase = u.layerFromBase;

        world.textures.insert_or_assign(u.entity, newTexComp);
    }

    animationUpdates_.clear();
}
// Haupt-Render-Funktion
void WorldBase::renderAllEntities(double deltaTime) {
    getllAnimationLayer();

    shader.use();

    // ViewProj vorbereiten
    glm::mat4 projection = window->getProjektion();
    glm::mat4 view = camera.GetViewMatrix();
    glm::mat4 viewProj = projection * view;

    shader.setMat4("uViewProj", viewProj);

    // Alle Meshes durchgehen
    const std::vector<Mesh> &allMeshes = MeshLibrary::getMeshes();

    for (MeshID meshID = 0; meshID < static_cast<uint32_t>(allMeshes.size()); ++meshID) {
        const Mesh &meshRef = allMeshes[meshID];
        const Mesh_key meshKey{meshID};

        // Alle Entities mit genau diesem Mesh sammeln
        std::vector<ecs::Entity> entitiesForThisMesh =
                world.mesh_key.getAllEntitiesEqualTo(meshKey);

        // 1. Split in zwei Kategorien:
        //    A) untexturedEntities: entweder keine TextureComponent oder useTexture == false
        //    B) texturedEntitiesByID[textureID] = Liste Entities
        std::vector<ecs::Entity> untexturedEntities;
        std::unordered_map<int, std::vector<ecs::Entity> > texturedEntitiesByID;

        untexturedEntities.reserve(entitiesForThisMesh.size());

        for (ecs::Entity entity: entitiesForThisMesh) {
            bool hasTextureComp = world.textures.has(entity);
            bool hasUseTextureFlag = world.useTextures.has(entity);
            bool wantsTexture = hasUseTextureFlag && world.useTextures.get(entity).value;


            if (!hasTextureComp || !wantsTexture) {
                // → nur Farbe
                untexturedEntities.push_back(entity);
                continue;
            }

            // ab hier: darf Textur nutzen
            int textureID = world.textures.get(entity).textureID;
            texturedEntitiesByID[textureID].push_back(entity);
        }

        // 2. Zuerst die untexturierten einmal zeichnen (reine Farbe)
        {
            std::vector<Instance3D> untexturedInstanceBuffer;
            untexturedInstanceBuffer.reserve(untexturedEntities.size());

            for (ecs::Entity entity: untexturedEntities) {
                Instance3D instanceData;
                if (!buildInstanceForEntity(entity, instanceData, world)) {
                    continue; // kein Transform -> skip
                }

                // Wichtig: hier explizit sagen "keine Textur benutzen"
                instanceData.useTexture = 0;
                instanceData.textureLayer = 0; // egal / dummy

                untexturedInstanceBuffer.push_back(instanceData);
            }

            shader.setBool("uUseTexture", false);
            //   std::cout << "Gezeichnet werder Anzahl entities: " << untexturedInstanceBuffer.size() << "\n";
            drawBatch(meshRef, untexturedInstanceBuffer);
        }

        // 3. Dann texturierte Entities gruppiert pro textureID
        shader.setBool("uUseTexture", true);

        for (auto &pairTextureList: texturedEntitiesByID) {
            int textureID = pairTextureList.first;
            std::vector<ecs::Entity> &entitiesWithThatTexture = pairTextureList.second;

            // GPU-Textur binden
            TextureManager::bindTextureArray(textureID, 0);

            // Instancing-Puffer für genau diese Textur
            std::vector<Instance3D> texturedInstanceBuffer;
            texturedInstanceBuffer.reserve(entitiesWithThatTexture.size());

            for (ecs::Entity entity: entitiesWithThatTexture) {


                Instance3D instanceData;
                if (!buildInstanceForEntity(entity, instanceData, world)) {
                    continue; // kein Transform -> skip
                }

                // Hier Textur aktivieren
                instanceData.useTexture = 1;
                const TextureComponent &texComp = world.textures.get(entity);

                // Wir haben zwei Fälle:
                // 1. Du hast getllAnimationLayer() schon aufgerufen (machst du am Frame-Anfang),
                //    dann steht texComp.layerFromBase bereits auf dem aktuellen Frame-Offset.
                // 2. texComp.baseLayer ist der Startlayer des Spritesheets.

                instanceData.textureLayer = texComp.baseLayer + texComp.layerFromBase;                // Falls textureLayer != textureID bei dir unterschiedlich gedacht ist,
                // passe das an. Im simpelsten Fall ist es das gleiche.

                texturedInstanceBuffer.push_back(instanceData);
            }

            drawBatch(meshRef, texturedInstanceBuffer);
        }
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
