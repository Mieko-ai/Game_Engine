//
// Created by Konstantin on 03.09.2025.
//
#include "world/WorldBase.h"
#include "world/Chunk.h"
#include <iostream>
#include <thread>

#include "core/Window.h"
#include "glm/fwd.hpp"
#include "../../include/Resource Manager/MeshLibrary.h"
#include "glm/ext/matrix_clip_space.hpp"
#include "Resource Manager/ShaderLibary.h"


#ifndef ENABLE_TEXTURE_DEBUG_LOGS
#define ENABLE_TEXTURE_DEBUG_LOGS 0
#endif


ThreadSafeQueue<ecs::Animation_to_GPU> animationLayer_to_GPU_Entity;

#if ENABLE_TEXTURE_DEBUG_LOGS
namespace {
    void logTextureDebugState(const ecs::Ecs_Datenbank &world, ecs::Entity entity) {
        bool hasTextureComp = world.textures.has(entity);
        bool hasUseTextureFlag = world.useTextures.has(entity);
        bool hasHandle = world.texture_handle.has(entity);
        bool wantsTexture = hasUseTextureFlag && world.useTextures.get(entity).value;

        std::cerr << "[TextureDebug] entity=" << entity
                << " hasTexComp=" << hasTextureComp
                << " hasUseTexFlag=" << hasUseTextureFlag
                << " wantsTex=" << wantsTexture
                << " hasHandle=" << hasHandle;

        if (hasHandle) {
            TextureHandle handle = world.texture_handle.get(entity).handle;
            bool ready = TextureManager::isTextureReady(handle);
            int texID = ready ? TextureManager::getTextureIDFromHandle(handle) : -1;

            std::cerr << " handle=" << handle
                    << " ready=" << ready
                    << " texID=" << texID;
        }

        std::cerr << std::endl;
    }
} // namespace
#endif


WorldBase::WorldBase(Ecs_Datenbank &world, Loaderloop &loader, Window *window) :
    ecs_datenbank(world),
    loaderloop_(loader),
    Entity_shader("assets/shaders/vertex_shader.glsl","assets/shaders/fragment_shader.glsl"),
    Glowing_shader("assets/shaders/vertex_shader.glsl","assets/shaders/outlineColor_framentShader.glsl"),
    window(window),
    inputManager(window) {
    // Konstruktor: UpdateLoop bekommt Callback
    glEnable(GL_DEPTH_TEST); // einmalig
    camera = Camera(glm::vec3(0, 10, 80));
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

void WorldBase::startUpdateLoop() {
    updateLoop = std::make_unique<Gameloop>(this);
    updateLoop->start();
}


void WorldBase::update(float deltaTime) {
    // daten im ecs richtig einbinden
    loaderloop_.take_ready_cpu(readyCpuResults_);
    std::vector<GpuWorldUpdate> gpuApplyUpdates;
    loaderloop_.readyGpuApplyQueue_.drain_into(gpuApplyUpdates);

    auto worldWriteLock = ecs_datenbank.lockForWrite();
    if (!readyCpuResults_.empty()) {
        for (const auto &data: readyCpuResults_) {
            Entity_Loader loader;
            GpuLoadRequest gpuRequest = loader.insertCPUData(data, ecs_datenbank);
            loaderloop_.requestGpuQueue_.push(gpuRequest);
        }
    }

    for (const auto &gpuUpdate: gpuApplyUpdates) {
        Entity_Loader loader;
        loader.applyGpuUpdate(gpuUpdate, ecs_datenbank);
    }

    readyCpuResults_.clear();

    updateAllAnimationsAndApply(deltaTime);
    buildSnapshot(ecs_datenbank, gRenderSync, deltaTime);

    worldWriteLock.unlock();
    inputManager.processInput();
}


// Helfer: baut aus einer Entity ein Instance3D und hängt es an instanceBuffer an.
// Gibt false zurück, wenn Entity nicht zeichnen soll (z.B. keine Transform)
bool WorldBase::buildInstanceForEntity(
    ecs::Entity entity,
    Instance3D &outInstance,
    const Ecs_Datenbank &world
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


    outInstance = instanceData;
    return true;
}

void WorldBase::updateAllAnimationsAndApply(double deltaTime) {
    const auto animation_entities = ecs_datenbank.animation_states.entities();

    for (Entity entity: animation_entities) {
        if (!ecs_datenbank.animations.has(entity) || !ecs_datenbank.textures.has(entity)) {
            continue;
        }

        auto &animationSet = ecs_datenbank.animations.get(entity);
        auto &animState = ecs_datenbank.animation_states.get(entity);

        auto clipIt = animationSet.clips.find(animState.currentClipName);
        if (clipIt == animationSet.clips.end() && !animationSet.defaultClipName.empty()) {
            clipIt = animationSet.clips.find(animationSet.defaultClipName);
            if (clipIt != animationSet.clips.end()) {
                animState.currentClipName = animationSet.defaultClipName;
                ecs_datenbank.animation_states.insert_or_assign(entity, animState);
            }
        }

        if (clipIt == animationSet.clips.end()) {
            continue;
        }

        const auto &clip = clipIt->second;
        if (clip.frameCount <= 0) {
            continue;
        }

        double fps = clip.framesPerSecond;
        int frameCount = clip.frameCount;
        int startFrameIndex = clip.startFrameIndex;
        int localFrameIndex = int(glfwGetTime() * fps) % frameCount;
        int layerFromBase = startFrameIndex + localFrameIndex;

        auto texComp = ecs_datenbank.textures.get(entity);
        texComp.layerFromBase = layerFromBase;
        ecs_datenbank.textures.insert_or_assign(entity, texComp);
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

// Haupt-Render-Funktion
void WorldBase::renderAllEntities(double deltaTime) {

    renderFrame(gRenderSync);          // normale Szene

//    renderFrameBigger(gRenderSync);    // dieselben Meshes, aber größer + anderer Shader


}

void WorldBase::renderFrame(RenderSync &renderSync) {
    int readIndex = renderSync.currentReadIndex.load(std::memory_order_acquire);
    renderSync.renderInUseIndex.store(readIndex, std::memory_order_release);
    const RenderSnapshot &snapshotForRender = renderSync.snapshots[readIndex];


    for (const auto &[shaderId, meshBuckets]: snapshotForRender.shaderBuckets) {


        if (shaderId == ShaderType::NONE) {
            continue;
        }
        Shader shader = ShaderLibrary::get(shaderId);
        shader.use();
     //   printf("ShaderID: %d\n", shaderId);


        int texLoc = glGetUniformLocation(Entity_shader.ID, "uTexArray");
        glUniform1i(texLoc, 0);


        // ViewProj vorbereiten
        glm::mat4 projection = window->getProjektion();
        glm::mat4 view = camera.GetViewMatrix();
        glm::mat4 viewProj = projection * view;

        shader.setMat4("uViewProj", viewProj);
        shader.setVec3("outlineColorIN" , glm::vec3(1.0f, 1.0f, 1.0f));


        for (const auto &[meshId, textureBuckets]: meshBuckets) {
            const Mesh *meshRef = MeshLibrary::get(meshId);
            if (!meshRef) {
                continue;
            }
            glBindVertexArray(meshRef->vao);

            for (const auto &[textureId, instanceBucket]: textureBuckets) {
                bool textureReady = textureId != -1 && TextureManager::isTextureReady(textureId);

                shader.setBool("uUseTexture", textureReady);

                if (textureReady) {
                    TextureManager::bindFromHandle(textureId, 0);
                }
                //       std::cout << "TextureID: " << textureId << " ready: " << textureReady << "\n";
                //       std::cout << "TextureLayer: " << instanceBucket.instances[0].textureLayer << std::endl;
                drawInstanced(instanceBucket.instances, meshRef);
            }
        }
    }
    renderSync.renderInUseIndex.store(-1, std::memory_order_release);
}


void WorldBase::renderFrameBigger(RenderSync &renderSync) {
    int readIndex = renderSync.currentReadIndex.load(std::memory_order_acquire);
    renderSync.renderInUseIndex.store(readIndex, std::memory_order_release);
    const RenderSnapshot &snapshotForRender = renderSync.snapshots[readIndex];


    for (const auto &[shaderId, meshBuckets]: snapshotForRender.shaderBuckets) {
        Glowing_shader.use();

        Glowing_shader.setVec3("outlineColorIN" , glm::vec3(1.0f, 1.0f, 1.0f));

        int texLoc = glGetUniformLocation(Glowing_shader.ID, "uTexArray");
        glUniform1i(texLoc, 0);


        // ViewProj vorbereiten
        glm::mat4 projection = window->getProjektion();
        glm::mat4 view = camera.GetViewMatrix();
        glm::mat4 viewProj = projection * view;

        Glowing_shader.setMat4("uViewProj", viewProj);


        for (const auto &[meshId, textureBuckets]: meshBuckets) {
            const Mesh *meshRef = MeshLibrary::get(meshId);
            if (!meshRef) {
                continue;
            }
            glBindVertexArray(meshRef->vao);

            for (const auto &[textureId, instanceBucket]: textureBuckets) {
                bool textureReady = textureId != -1 && TextureManager::isTextureReady(textureId);

                Glowing_shader.setBool("uUseTexture", textureReady);

                if (textureReady) {
                    TextureManager::bindFromHandle(textureId, 0);
                }

                // Instanzen WIRKLICH ändern (Referenz, nicht Kopie!)
                // Kopie
                std::vector<Instance3D> scaledInstances = instanceBucket.instances;
                for (auto &instance: scaledInstances) {
                    instance.scaleX *= 1.1f;
                    instance.scaleY *= 1.1f;
                    instance.scaleZ *= 1.1f;
                }


                // Jetzt MUSST du den Instancing Buffer updaten, sonst sieht die GPU die Änderungen nicht.

                drawInstanced(scaledInstances, meshRef);
            }
        }
    }
    renderSync.renderInUseIndex.store(-1, std::memory_order_release);
}


void WorldBase::drawInstanced(const std::vector<Instance3D> &instanceBuffer, const Mesh *meshRef) {
    uploadInstances(
        meshRef->vboInstances,
        instanceBuffer.data(),
        instanceBuffer.size()
    );

    glDrawElementsInstanced(
        GL_TRIANGLES,
        meshRef->indexCount,
        GL_UNSIGNED_SHORT,
        nullptr,
        static_cast<GLsizei>(instanceBuffer.size())
    );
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

glm::vec2 WorldBase::getEntityScreenPosition(Entity entity) {
    // Prüfen ob Entity existiert und Transform-Komponente hat
    if (!ecs_datenbank.transforms.has(entity))
        return glm::vec2(-1.0f); // ungültig = unsichtbar

    const auto &transform = ecs_datenbank.transforms.get(entity);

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

void WorldBase::buildSnapshot(ecs::Ecs_Datenbank &world, RenderSync &renderSync, double deltaTime) {
    int currentReadIndex = renderSync.currentReadIndex.load(std::memory_order_acquire);
    int writeIndex = 1 - currentReadIndex; // anderen Buffer nehmen

    while (renderSync.renderInUseIndex.load(std::memory_order_acquire) == writeIndex) {
        std::this_thread::yield();
    }

    RenderSnapshot &writeSnapshot = renderSync.snapshots[writeIndex];
    writeSnapshot.shaderBuckets.clear();
    writeSnapshot.deltaTime = deltaTime;

    for (Entity entityId = 0; entityId < world.entityManager.entityCount(); ++entityId) {
        if (!world.entityManager.isAlive(entityId)) continue;

        if (!world.transforms.has(entityId) ||
            !world.mesh_key.has(entityId) ||
            !world.shader_key.has(entityId)) {
            continue;
        }

#if ENABLE_TEXTURE_DEBUG_LOGS
        static int logBudget = 200; // begrenzt die Log-Spam-Menge
        if (logBudget > 0) {
            logTextureDebugState(world, entityId);
            --logBudget;
        }
#endif

        //  const auto& transformComponent   = world.transforms.get(entityId);
        const auto &meshKey = world.mesh_key.get(entityId);
        int textureId = -1;

        bool hasTextureHandle = world.texture_handle.has(entityId);
        bool hasUseTextureComponent = world.useTextures.has(entityId);
        bool useTextureFlag = hasUseTextureComponent ? world.useTextures.get(entityId).value : true;
        // Default = true (falls du willst)

        if (hasTextureHandle && useTextureFlag) {
            const auto &textureHandle = world.texture_handle.get(entityId);
            if (TextureManager::isTextureReady(textureHandle.handle)) {
                textureId = textureHandle.handle;
            }
        }

        const auto &shaderKey = world.shader_key.get(entityId);

        Instance3D instanceData;
        instanceData.useTexture = 1;
        if (!buildInstanceForEntity(entityId, instanceData, world)) {
            continue; // kein Transform -> skip
        }

        ShaderType shaderId = shaderKey.value;
        MeshID meshId = meshKey.value;

        auto &shaderBucket = writeSnapshot.shaderBuckets[shaderId];
        auto &meshBucket = shaderBucket[meshId];
        auto &textureBucket = meshBucket[textureId];

        textureBucket.instances.push_back(instanceData);
    }
    renderSync.currentReadIndex.store(writeIndex, std::memory_order_release);
}


void WorldBase::renderallEntitiesOld() {
    Entity_shader.use();

    // ViewProj vorbereiten
    glm::mat4 projection = window->getProjektion();
    glm::mat4 view = camera.GetViewMatrix();
    glm::mat4 viewProj = projection * view;

    Entity_shader.setMat4("uViewProj", viewProj);

    // Alle Meshes durchgehen
    const std::vector<Mesh> &allMeshes = MeshLibrary::getMeshes();

    for (MeshID meshID = 0; meshID < static_cast<uint32_t>(allMeshes.size()); ++meshID) {
        const Mesh &meshRef = allMeshes[meshID];
        const Mesh_key meshKey{meshID};

        // Alle Entities mit genau diesem Mesh sammeln
        std::vector<ecs::Entity> entitiesForThisMesh =
                ecs_datenbank.mesh_key.getAllEntitiesEqualTo(meshKey);

        // 1. Split in zwei Kategorien:
        //    A) untexturedEntities: entweder keine TextureComponent oder useTexture == false
        //    B) texturedEntitiesByID[textureID] = Liste Entities
        std::vector<ecs::Entity> untexturedEntities;
        std::unordered_map<int, std::vector<ecs::Entity> > texturedEntitiesByID;

        untexturedEntities.reserve(entitiesForThisMesh.size());

        for (ecs::Entity entity: entitiesForThisMesh) {
            bool hasTextureComp = ecs_datenbank.textures.has(entity);
            bool hasUseTextureFlag = ecs_datenbank.useTextures.has(entity);
            bool wantsTexture = hasUseTextureFlag && ecs_datenbank.useTextures.get(entity).value;


            if (!hasTextureComp || !wantsTexture) {
                // → nur Farbe
                untexturedEntities.push_back(entity);
                continue;
            }

            // neu:
            TextureHandle handle = ecs_datenbank.texture_handle.get(entity).handle;
            if (!TextureManager::isTextureReady(handle)) {
                continue; // noch nicht geladen, skippen oder placeholder
            }
            int textureID = TextureManager::getTextureIDFromHandle(handle);

            texturedEntitiesByID[textureID].push_back(entity);
        }

        // 2. Zuerst die untexturierten einmal zeichnen (reine Farbe)
        {
            std::vector<Instance3D> untexturedInstanceBuffer;
            untexturedInstanceBuffer.reserve(untexturedEntities.size());

            for (ecs::Entity entity: untexturedEntities) {
                Instance3D instanceData;
                if (!buildInstanceForEntity(entity, instanceData, ecs_datenbank)) {
                    continue; // kein Transform -> skip
                }

                // Wichtig: hier explizit sagen "keine Textur benutzen"
                instanceData.useTexture = 0;
                instanceData.textureLayer = 0; // egal / dummy

                untexturedInstanceBuffer.push_back(instanceData);
            }

            Entity_shader.setBool("uUseTexture", false);
            //   std::cout << "Gezeichnet werder Anzahl entities: " << untexturedInstanceBuffer.size() << "\n";
            drawBatch(meshRef, untexturedInstanceBuffer);
        }

        // 3. Dann texturierte Entities gruppiert pro textureID
        Entity_shader.setBool("uUseTexture", true);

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
                if (!buildInstanceForEntity(entity, instanceData, ecs_datenbank)) {
                    continue; // kein Transform -> skip
                }

                // Hier Textur aktivieren
                instanceData.useTexture = 1;
                const TextureComponent &texComp = ecs_datenbank.textures.get(entity);

                // Wir haben zwei Fälle:
                // 1. Du hast getllAnimationLayer() schon aufgerufen (machst du am Frame-Anfang),
                //    dann steht texComp.layerFromBase bereits auf dem aktuellen Frame-Offset.
                // 2. texComp.baseLayer ist der Startlayer des Spritesheets.

                instanceData.textureLayer = texComp.baseLayer + texComp.layerFromBase;
                // Falls textureLayer != textureID bei dir unterschiedlich gedacht ist,
                // passe das an. Im simpelsten Fall ist es das gleiche.

                texturedInstanceBuffer.push_back(instanceData);
            }

            drawBatch(meshRef, texturedInstanceBuffer);
        }
    }
}
