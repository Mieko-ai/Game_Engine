//
// Created by Konstantin on 03.09.2025.
//
#include "world/WorldBase_old.h"
#include "../../../Engine_/world/Chunk.h"
#include <functional>
#include <iostream>
#include <thread>

#include "../Health/HealthSystem.h"
#include "core/Camera.h"
#include "../../../Engine_/core/GameLoop.h"
#include "glm/fwd.hpp"

#include "Physiks/CollisionSystem.h"
#include "Resources/audio/audio.h"
#include "Physiks/PhysiksSystem.h"
#include "Behavior/BehaviorSystem.h"
#include "../../../Engine_/resources/ImGUIManager.h"

#include "../../../Engine_/resources/TexturLibary/TextureManager.h"
#include "../../../Engine_/resources/MeshLibary/MeshLibrary.h"
#include "../../../Engine_/resources/ShaderLibary/ShaderLibary.h"


#ifndef ENABLE_TEXTURE_DEBUG_LOGS
#define ENABLE_TEXTURE_DEBUG_LOGS 0
#endif


#if ENABLE_TEXTURE_DEBUG_LOGS
namespace {
    void logTextureDebugState(const ecs::EcsDatenbank &world, ecs::Entity entity) {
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


WorldBase_old::WorldBase_old(Window &window) : ecs_datenbank(), window(window), inputManager(window) {
}

void WorldBase_old::requestStop() {
    if (updateLoop) updateLoop->requestStop();
}

void WorldBase_old::waitForStop() {
    if (updateLoop) updateLoop->waitForStop();
}

void WorldBase_old::stop() {
    requestStop();
    waitForStop();
}

WorldBase_old::~WorldBase_old() {
    //audio stoppen;
    for (Entity e : ecs_datenbank.animationSounds.entities()) {
        auto& soundMap = ecs_datenbank.animationSounds.get(e);

        if (soundMap.currentlyPlayingSound != INVALID_SOUND_ID) {
            audio::stop_sound(soundMap.currentlyPlayingSound);
        }

    }

    ecs_datenbank.resetEcs();
    // Update-Loop sicher stoppen, bevor Daten zerstört werden
    if (updateLoop) {
        updateLoop->stop();
        updateLoop.reset();
    }
    for (auto &pair: chunks) {
        delete pair.second;
    }
    chunks.clear();
    lightShader.resetList();
}

void WorldBase_old::setUpWorld() {
    camera = Camera(glm::vec3(0, 10, 15.74));
}

void WorldBase_old::startUpdateLoop() {
   // updateLoop = std::make_unique<GameLoop>(this);
    updateLoop->start();
}

void WorldBase_old::updateLoader() {
    // daten im Ecs richtig einbinden vom LoaderLoop
    Loaderloop::take_ready_cpu(readyCpuResults_);

    if (!readyCpuResults_.empty()) {
        for (const auto &data: readyCpuResults_) {
            EntityLoader loader;
            loader.commitToWorld(data, ecs_datenbank);
        }
    }
    readyCpuResults_.clear();
}

void WorldBase_old::forceLoad() {
    Loaderloop::waitUntilDone();          // blockiert bis alle Jobs fertig
    Loaderloop::take_ready_cpu(readyCpuResults_);  // drain (non-blocking)

    for (const auto& data : readyCpuResults_) {
        EntityLoader loader;
        loader.commitToWorld(data, ecs_datenbank);
    }
    readyCpuResults_.clear();
}


std::vector<glm::vec3> BoxMeshToLineVertices(const Box &box, const Transformation &transformation) {
    std::vector<glm::vec3> lineVertices;

    // Halbextents berechnen (halbe Länge in jede Richtung)
    glm::vec3 halfExtent = box.length * 0.5f;
    glm::vec3 center = transformation.position + box.offset;

    // Die 8 Eckpunkte des Quaders berechnen
    glm::vec3 bottomLeftFront = center + glm::vec3(-halfExtent.x, -halfExtent.y, -halfExtent.z);
    glm::vec3 bottomRightFront = center + glm::vec3(halfExtent.x, -halfExtent.y, -halfExtent.z);
    glm::vec3 topRightFront = center + glm::vec3(halfExtent.x, halfExtent.y, -halfExtent.z);
    glm::vec3 topLeftFront = center + glm::vec3(-halfExtent.x, halfExtent.y, -halfExtent.z);

    glm::vec3 bottomLeftBack = center + glm::vec3(-halfExtent.x, -halfExtent.y, halfExtent.z);
    glm::vec3 bottomRightBack = center + glm::vec3(halfExtent.x, -halfExtent.y, halfExtent.z);
    glm::vec3 topRightBack = center + glm::vec3(halfExtent.x, halfExtent.y, halfExtent.z);
    glm::vec3 topLeftBack = center + glm::vec3(-halfExtent.x, halfExtent.y, halfExtent.z);

    // Vorderseite (4 Kanten)
    lineVertices.push_back(bottomLeftFront);
    lineVertices.push_back(bottomRightFront);

    lineVertices.push_back(bottomRightFront);
    lineVertices.push_back(topRightFront);

    lineVertices.push_back(topRightFront);
    lineVertices.push_back(topLeftFront);

    lineVertices.push_back(topLeftFront);
    lineVertices.push_back(bottomLeftFront);

    // Rückseite (4 Kanten)
    lineVertices.push_back(bottomLeftBack);
    lineVertices.push_back(bottomRightBack);

    lineVertices.push_back(bottomRightBack);
    lineVertices.push_back(topRightBack);

    lineVertices.push_back(topRightBack);
    lineVertices.push_back(topLeftBack);

    lineVertices.push_back(topLeftBack);
    lineVertices.push_back(bottomLeftBack);

    // Verbindende Kanten (4 Kanten)
    lineVertices.push_back(bottomLeftFront);
    lineVertices.push_back(bottomLeftBack);

    lineVertices.push_back(bottomRightFront);
    lineVertices.push_back(bottomRightBack);

    lineVertices.push_back(topLeftFront);
    lineVertices.push_back(topLeftBack);

    lineVertices.push_back(topRightFront);
    lineVertices.push_back(topRightBack);

    return lineVertices;
}

std::vector<glm::vec3> SphereMeshToLineVertices(const Sphere &sphereMesh, const Transformation &transformation) {
    std::vector<glm::vec3> lineVertices;

    glm::vec3 center = transformation.position + sphereMesh.offset;

    // Parameter für die Qualität des Kreises
    const int segments = 32;
    const float step = 2.0f * M_PI / static_cast<float>(segments);

    // Drei Hauptkreise zeichnen (in den drei Hauptebenen XY, XZ, YZ)

    // XY-Ebene (horizontaler Kreis)
    for (int i = 0; i < segments; ++i) {
        float angle1 = i * step;
        float angle2 = (i + 1) * step;

        float x1 = center.x + sphereMesh.radius * std::cos(angle1);
        float y1 = center.y + sphereMesh.radius * std::sin(angle1);
        float z1 = center.z;

        float x2 = center.x + sphereMesh.radius * std::cos(angle2);
        float y2 = center.y + sphereMesh.radius * std::sin(angle2);
        float z2 = center.z;

        lineVertices.push_back(glm::vec3(x1, y1, z1));
        lineVertices.push_back(glm::vec3(x2, y2, z2));
    }

    // XZ-Ebene (vertikaler Kreis, vorne-hinten)
    for (int i = 0; i < segments; ++i) {
        float angle1 = i * step;
        float angle2 = (i + 1) * step;

        float x1 = center.x + sphereMesh.radius * std::cos(angle1);
        float y1 = center.y;
        float z1 = center.z + sphereMesh.radius * std::sin(angle1);

        float x2 = center.x + sphereMesh.radius * std::cos(angle2);
        float y2 = center.y;
        float z2 = center.z + sphereMesh.radius * std::sin(angle2);

        lineVertices.push_back(glm::vec3(x1, y1, z1));
        lineVertices.push_back(glm::vec3(x2, y2, z2));
    }

    // YZ-Ebene (vertikaler Kreis, links-rechts)
    for (int i = 0; i < segments; ++i) {
        float angle1 = i * step;
        float angle2 = (i + 1) * step;

        float x1 = center.x;
        float y1 = center.y + sphereMesh.radius * std::cos(angle1);
        float z1 = center.z + sphereMesh.radius * std::sin(angle1);

        float x2 = center.x;
        float y2 = center.y + sphereMesh.radius * std::cos(angle2);
        float z2 = center.z + sphereMesh.radius * std::sin(angle2);

        lineVertices.push_back(glm::vec3(x1, y1, z1));
        lineVertices.push_back(glm::vec3(x2, y2, z2));
    }

    return lineVertices;
}


void addColliderGeometryToDebugVisualization(LineVerticesSnapshotContent &hit_box_snapshot_content, Entity entity,
                                             EcsDatenbank &ecs_datenbank) {
    CollisionBody collider = ecs_datenbank.colliders.get(entity);
    const Transformation &transformation = ecs_datenbank.transforms.getWorldTransformation(entity);
    for (Box box: collider.boxes) {
        /*START_USER_CODE*/
        std::vector<glm::vec3> boxVertices = BoxMeshToLineVertices(box, transformation);
        hit_box_snapshot_content.lineVertices.insert(hit_box_snapshot_content.lineVertices.end(), boxVertices.begin(),
                                                     boxVertices.end()); /*END_USER_CODE*/
    }
    for (Sphere sphere: collider.spheres) {
        /*START_USER_CODE*/
        std::vector<glm::vec3> sphereVertices = SphereMeshToLineVertices(sphere, transformation);
        hit_box_snapshot_content.lineVertices.insert(hit_box_snapshot_content.lineVertices.end(),
                                                     sphereVertices.begin(), sphereVertices.end()); /*END_USER_CODE*/
    }
}

void WorldBase_old::uploadHitBoxenInLineVertices(){
    if (showHitboxes) {
        globalLineVerticesSnapshotContent.isShown = true;
        auto const colliderEntity = ecs_datenbank.colliders.entities();
        for (Entity entity: colliderEntity) {
            if (!ecs_datenbank.colliders.has(entity)) continue;
            addColliderGeometryToDebugVisualization(globalLineVerticesSnapshotContent, entity, ecs_datenbank);
        }
    } else {
        globalLineVerticesSnapshotContent.isShown = false;
    }
}

void WorldBase_old::buildSnapShot() {
}

void WorldBase_old::update(float deltaTime) {

    updateLoader();

    //HitBoxen in lineVertices schreiben
    uploadHitBoxenInLineVertices();

    // Linien dem Render übergeben
    lineVerticesSnapShot.buildSnapshot(globalLineVerticesSnapshotContent);
    globalLineVerticesSnapshotContent.lineVertices.clear();

    // erster Frame: initiale Überlappungen auflösen bevor Gravity greift
    if (firstFrame) {
        for (int i = 0; i < 3; ++i) {
            collisionEvents(ecs_datenbank, 0.0f);
            wallCollision(ecs_datenbank);
        }
        firstFrame = false;
    }



    // physiks
    const float clampedDelta = std::min(deltaTime, 0.05f);
    simulateGravity(ecs_datenbank, clampedDelta);
    collisionEvents(ecs_datenbank, clampedDelta);
    wallCollision(ecs_datenbank);


    updateBehaviour(ecs_datenbank, inputManager, reloadCallback, deltaTime);
    useHealth(ecs_datenbank, deltaTime);


    // für den Render daten übergabe
    updateAllAnimationsAndApply(deltaTime);
    addEntitiesToRenderSnapshot(ecs_datenbank, deltaTime);


    lightShader.update(ecs_datenbank);
    renderSnapShot.buildSnapshot(stagingRenderSnapshot);
   // stagingRenderSnapshot.shaderBuckets.clear();

    ImGUIManager::buildEcsSnapShotForDebugSystem(ecs_datenbank);
}

// Helfer: baut aus einer Entity ein Instance3D und hängt es an instanceBuffer an.
// Gibt false zurück, wenn Entity nicht zeichnen soll (z.B. keine Transform)
bool WorldBase_old::buildInstanceForEntity(
    Entity entity,
    Instance3D &outInstance,
    const EcsDatenbank &world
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


    // ggf. _padding2 falls du hast

    // Transform ist Pflicht. Ohne Transform wird nicht gezeichnet.
    if (!world.transforms.has(entity)) {
        return false;
    }

    Transformation transformComponent = world.transforms.getWorldTransformation(entity);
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
        const auto &texComp = world.textures.get(entity);
        int baseLayer    = TextureManager::getBaseLayerFromHandle(texComp.handle);
        int layerFromBase = texComp.layerFromBase;
        instanceData.textureLayer = baseLayer + layerFromBase;
    }


    outInstance = instanceData;
    return true;
}

void WorldBase_old::updateAllAnimationsAndApply(double deltaTime) {
    const auto animation_entities = ecs_datenbank.animation.entities();
    std::vector<std::pair<Entity, std::function<void(Entity)>>> pendingCallbacks;

    for (Entity entity : animation_entities) {
        if (!ecs_datenbank.textures.has(entity)) {
            continue;
        }

        auto &animState = ecs_datenbank.animation.get(entity);

        auto clipIt = animState.clips.find(animState.currentClipName);

        if (clipIt == animState.clips.end()) {
            if (animState.defaultClipName.empty()) {
                continue;  // Keine Animation möglich
            }
            clipIt = animState.clips.find(animState.defaultClipName);
            if (clipIt == animState.clips.end()) {
                continue;  // Default clip auch nicht da
            }
            animState.currentClipName = animState.defaultClipName;
        }

        const AnimationClip &clip = clipIt->second;

        if (clip.frameCount <= 0) {
            continue;
        }

        // Audio-Trigger: vorherigen Sound stoppen und neuen abspielen wenn sich der Clip ändert
        if (animState.currentClipName != animState.previousClipName) {
            const std::string oldClipName = animState.previousClipName;
            animState.previousClipName = animState.currentClipName;
            if (ecs_datenbank.animationSounds.has(entity)) {
                auto& soundMap = ecs_datenbank.animationSounds.get(entity);
                if (soundMap.currentlyPlayingSound != INVALID_SOUND_ID) {
                    auto oldClipIt = animState.clips.find(oldClipName);
                    const bool wasInterruptible = oldClipIt != animState.clips.end()
                                                  && oldClipIt->second.isInterruptible;
                    const bool wasOneShot = oldClipIt != animState.clips.end()
                                            && oldClipIt->second.isOneShot;
                    // Loop-Sounds stoppen; One-Shot-Sounds bis zum Ende spielen lassen
                    if (!wasInterruptible && !wasOneShot) {
                        audio::stop_sound(soundMap.currentlyPlayingSound);
                    }
                    soundMap.currentlyPlayingSound = INVALID_SOUND_ID;
                }
                // Neuen Sound starten — Loop-Animationen loopen den Sound
                auto it = soundMap.clipSounds.find(animState.currentClipName);
                if (it != soundMap.clipSounds.end()) {
                    const bool loopSound = !clip.isOneShot;
                    audio::play_sound(it->second, loopSound);
                    soundMap.currentlyPlayingSound = it->second;
                }
                ecs_datenbank.animationSounds.insert_or_assign(entity, soundMap);
            }
        }

        animState.currentTime += deltaTime;

        const double frameDuration = clip.frameCount / clip.framesPerSecond;

        if (animState.currentTime >= frameDuration) {
            if (animState.currentClipName != animState.defaultClipName) {
                // Callback einsammeln bevor Reset
                ecs_datenbank.animation.fireCallbackIfFinished(
                    entity, animState.currentClipName, pendingCallbacks);
                // One-shot: zurück zu default
                animState.currentClipName = animState.defaultClipName;
                animState.currentTime = 0.0f;
            } else {
                // default loopert
                animState.currentTime = std::fmod(animState.currentTime, frameDuration);
            }
        }

        const int localFrameIndex = std::min(
            static_cast<int>(animState.currentTime * clip.framesPerSecond),
            clip.frameCount - 1
        );
        const int layerFromBase = clip.startFrameIndex + localFrameIndex;

        auto texComp = ecs_datenbank.textures.get(entity);  // Kopie, kein &
        texComp.layerFromBase = layerFromBase;
        ecs_datenbank.textures.insert_or_assign(entity, texComp);

        ecs_datenbank.animation.insert_or_assign(entity, animState);
    }

    // Nach der Schleife feuern — Entity könnte im Callback zerstört werden
    for (auto& [entity, callback] : pendingCallbacks) {
        callback(entity);
    }
}

Chunk *WorldBase_old::getChunk(int cx, int cz) {
    auto key = std::make_pair(cx, cz);
    auto it = chunks.find(key);
    if (it != chunks.end()) {
        return it->second;
    }
    return nullptr;
}


void WorldBase_old::loadChunk(int cx, int cz) {
    auto key = std::make_pair(cx, cz);
    if (chunks.find(key) == chunks.end()) {
        chunks[key] = new Chunk(cx, cz);
        std::cout << "Chunk geladen: (" << cx << ", " << cz << ")\n";
    }
}

void WorldBase_old::render(double deltaTime) {
    inputManager.pollFromMainThread(); // GLFW-Calls immer vom Haupt-Thread

    MeshLibrary::handleMeshLoadRequest();
    TextureManager::processPendingUploads();

    renderEntities(); // normale Szene
  //  renderHitBoxen();
}

void WorldBase_old::renderChunks() {
    for (auto &pair: chunks) {
        pair.second->buildMesh();
    }
}


// Helfer: macht Upload + Draw für eine fertige Liste Instanzen
void WorldBase_old::drawBatch(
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


void WorldBase_old::drawHitBox(const std::vector<glm::vec3> &vecs) {
    if (vecs.empty()) return;

    unsigned int vertexArrayObject;
    unsigned int vertexBufferObject;

    glGenVertexArrays(1, &vertexArrayObject);
    glGenBuffers(1, &vertexBufferObject);

    glBindVertexArray(vertexArrayObject);

    glBindBuffer(GL_ARRAY_BUFFER, vertexBufferObject);
    glBufferData(GL_ARRAY_BUFFER,
                 sizeof(vecs[0]) * vecs.size(),
                 vecs.data(),
                 GL_STATIC_DRAW);

    // Position-Attribut aktivieren
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(glm::vec3), (void *) 0);
    glEnableVertexAttribArray(0);

    // Linien-Shader binden
    ShaderLibrary::bind(ShaderType::LINES_SHADER);

    // ViewProj-Matrix setzen
    glm::mat4 projection = window.getProjektion();
    glm::mat4 view = camera.GetViewMatrix();
    glm::mat4 viewProj = projection * view;

    Shader &lineShader = ShaderLibrary::get(ShaderType::LINES_SHADER);
    lineShader.setMat4("uViewProj", viewProj);

    // Linien zeichnen mit der korrekten Anzahl von Punkten
    glDrawArrays(GL_LINES, 0, vecs.size());

    // Ressourcen freigeben
    glDeleteVertexArrays(1, &vertexArrayObject);
    glDeleteBuffers(1, &vertexBufferObject);
}


void WorldBase_old::renderHitBoxen() {
    LineVerticesSnapshotContent hitBoxSnapshotContent = lineVerticesSnapShot.getSnapshot();
    if (!hitBoxSnapshotContent.isShown) return;
    drawHitBox(hitBoxSnapshotContent.lineVertices);
}

// Haupt-Render-Funktion

void WorldBase_old::renderEntities() {
    const RenderSnapshot &snapshotForRender = renderSnapShot.getSnapshot();
    // ViewProj vorbereiten
    glm::mat4 projection = window.getProjektion();
    glm::mat4 view = camera.GetViewMatrix();
    glm::mat4 viewProj = projection * view;


  //  for (const auto &[shaderId, meshBuckets]: snapshotForRender.shaderBuckets) {
   /*
    {
    if (shaderId == ShaderType::NONE) {
            continue;
        }
        Shader shader = ShaderLibrary::get(shaderId);
        shader.use();
        //   printf("ShaderID: %d\n", shaderId);

        if (lightShader.targetType == shaderId || shaderId == ShaderType::GLOWING_2D_SHADER || shaderId == lightShader.targetType2) {
            lightShader.setLights(shader);
        }

        int texLoc = glGetUniformLocation(shader.ID, "uTexArray");
        glUniform1i(texLoc, 0);

        //View und Projektion Matrix im shader seten und outline color auf standartfarbe
        //outline color ist für outlineColor_fragmentShader und nur für 2d meshes, deren textur kleiner ist
        shader.setMat4("uViewProj", viewProj);
        shader.setVec3("outlineColorIN", glm::vec3(1.0f, 1.0f, 1.0f));


        for (const auto &[meshId, textureBuckets]: meshBuckets) {
            const Mesh *meshRef = MeshLibrary::getMesh(meshId);
//           std::cout << "DrawMesh: " << meshId << std::endl; ad

            if (!meshRef) {
                continue;
            }
            glBindVertexArray(meshRef->vao);

            for (const auto &[texture_handle, instanceBucket]: textureBuckets) {
                bool textureReady = texture_handle != -1 && TextureManager::isTextureReady(texture_handle);

                bool useTexture = true;
                if (!textureReady || texture_handle == -2) {
                    useTexture = false;
                }
                shader.setBool("uUseTexture", textureReady);

                if (textureReady) {
                    TextureManager::bindFromHandle(texture_handle, 0);
                }

                drawInstanced(instanceBucket.instances, meshRef);
            }
        }
    }
    */
}


void WorldBase_old::drawInstanced(const std::vector<Instance3D> &instanceBuffer, const Mesh *meshRef) {
    if (instanceBuffer.empty()) {
        // FALL 1: World-Space Mesh
        glDrawElements(
            GL_TRIANGLES,
            meshRef->indexCount,
            GL_UNSIGNED_SHORT,
            nullptr
        );
    } else if (instanceBuffer.size() == 1) {
        // FALL 2: Ein Transform → normaler Draw
        uploadInstances(
            meshRef->vboInstances,
            instanceBuffer.data(),
            instanceBuffer.size()
        );
        glDrawElements(
            GL_TRIANGLES,
            meshRef->indexCount,
            GL_UNSIGNED_SHORT,
            nullptr
        );
    } else {
        // FALL 3: Instancing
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
}

void WorldBase_old::uploadInstances(GLuint vboInstances,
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

glm::vec2 WorldBase_old::getEntityScreenPosition(Entity entity) {
    // Prüfen ob Entity existiert und Transform-Komponente hat
    if (!ecs_datenbank.transforms.has(entity))
        return glm::vec2(-1.0f); // ungültig = unsichtbar

    const auto &transform = ecs_datenbank.transforms.get(entity);

    // --- Schritt 1: viewProj vorbereiten ---
    glm::mat4 projection = window.getProjektion();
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
    int w = window.getWidth();
    int h = window.getHeight();

    float screenX = (ndc.x * 0.5f + 0.5f) * static_cast<float>(w);
    float screenY = (1.0f - (ndc.y * 0.5f + 0.5f)) * static_cast<float>(h); // Y flip

    // --- Schritt 5: Sichtbarkeitscheck ---
    if (ndc.x < -1.0f || ndc.x > 1.0f || ndc.y < -1.0f || ndc.y > 1.0f)
        return glm::vec2(-1.0f); // außerhalb des Bildschirms

    return glm::vec2(screenX, screenY);
}

void WorldBase_old::addEntitiesToRenderSnapshot(EcsDatenbank &world, double deltaTime) {
    RenderSnapshot &writeSnapshot = stagingRenderSnapshot;
 //   writeSnapshot.deltaTime = deltaTime;

    for (Entity entityId = 0; entityId < world.entityManager.maxEntityId(); ++entityId) {
        if (!world.entityManager.isAlive(entityId)) continue;
        if (!world.shader_key.has(entityId)) continue;

        if (!world.mesh_key.has(entityId)) {
            if (world.mesh_handle.has(entityId)) {
                MeshHandle mesh_handle = world.mesh_handle.get(entityId);
                if (!MeshLibrary::isMeshReady(mesh_handle)) continue;
                MeshID mesh_id = MeshLibrary::getMeshIDFromHandle(mesh_handle);
                world.mesh_key.insert(entityId, Mesh_key{mesh_id});
            } else continue;
        }

        if (world.textures.has(entityId)) {
            int textureHandle = resolveTextureId(world, entityId);
            // -1 = noch nicht fertig → trotzdem rendern (Farbe), nicht überspringen
            addEntityToSnapshot(world, entityId, writeSnapshot,
                                textureHandle != -1 ? textureHandle : -2);
        } else {
            addEntityToSnapshot(world, entityId, writeSnapshot, -2);
        }
    }
}
// Haupt-Funktion (bleibt übersichtlich)
bool WorldBase_old::addEntityToSnapshot(EcsDatenbank& world, Entity entityId,
                                     RenderSnapshot& writeSnapshot, int textureId) {
    // kein resolveTextureId mehr hier
    Instance3D instanceData{};
    instanceData.useTexture = 1;
    if (!buildInstanceForEntity(entityId, instanceData, world)) return false;

    ShaderType shaderId = world.shader_key.get(entityId).value;
    MeshID     meshId   = world.mesh_key.get(entityId).value;

    insertIntoBucket(writeSnapshot, shaderId, meshId, textureId, instanceData);
    return true;
}


int WorldBase_old::resolveTextureId(EcsDatenbank &world, Entity entityId) {
    bool hasTextureHandle = world.textures.has(entityId);
    bool hasUseTextureComponent = world.useTextures.has(entityId);
    bool useTextureFlag = hasUseTextureComponent ? world.useTextures.get(entityId).value : true;

    if (hasTextureHandle && useTextureFlag) {
        const auto &textureHandle = world.textures.get(entityId).handle;
        if (TextureManager::isTextureReady(textureHandle)) {
            return textureHandle;
        }
    }

    return -1; // keine gültige Textur
}

void WorldBase_old::insertIntoBucket(
    RenderSnapshot &snapshot,
    ShaderType shaderId,
    MeshID meshId,
    int textureId,
    const Instance3D &instanceData
) {
  //  auto &shaderBucket = snapshot.shaderBuckets[shaderId];
 //   auto &meshBucket = shaderBucket[meshId];
  //  auto &textureBucket = meshBucket[textureId];

//    textureBucket.instances.push_back(instanceData);
}

EcsDatenbank &WorldBase_old::get_EcsDatenbank() {
    return ecs_datenbank;
}
