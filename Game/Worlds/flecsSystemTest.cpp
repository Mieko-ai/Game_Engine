//
// Created by Konstantin on 20.05.2026.
//

#include "flecsSystemTest.h"

#include "loading/CreateEntity.h"
#include <iostream>
#include <resources/EcsComponents.h>
#include "../../Engine_/resources/MeshLibary/MeshLibrary.h"

#include "TestTerrain.h"
#include "loading/CreateEntity.h"
#include "../../Engine_/render/LoadingScreen.h"
#include "render/GpuUploader.h"

// Paritätstest (Migrations-Schritt 7, temporär): erzwingt fillChunkFromDensity
// mit Gitter 1 und vergleicht jeden Chunk voxelweise gegen die alte manuelle
// Nahband-Logik. Abweichungen erscheinen als "[parity]"-Zeilen in der Konsole.
// GRÜN GELAUFEN (User-Abnahme) — aus; Hook fliegt im Cleanup ganz raus.
static constexpr bool kDensityParityCheck = true;

flecsSystemTest::flecsSystemTest(Window &window) : TerrainWorld(window), player(nullptr) {
}

flecsSystemTest::~flecsSystemTest() = default;

void flecsSystemTest::setUpWorld() {
    TerrainWorld::setUpWorld();


    // Kamera und Testobjekte verwenden dieselbe Bodenquelle wie die generierten
    // Voxel und Fernmeshes. Die Kamera startet über dem Spawnpunkt, nicht auf
    // einer fest eingetragenen Höhe.
    const int playerX = 20, playerZ = 0;
    const int blockX = 30, blockZ = 0;
    const float playerGroundY = static_cast<float>(testterrain::groundSurfaceY(playerX, playerZ));
    const float blockGroundY = static_cast<float>(testterrain::groundSurfaceY(blockX, blockZ));
    camera.Position = glm::vec3(static_cast<float>(playerX), playerGroundY + 48.0f,
                                static_cast<float>(playerZ));
#ifndef NDEBUG
    camera.setMovable(true);
#else
    camera.setMovable(false);
#endif

    camera.setMovable(true);
    // Start with the cursor captured for FPS-style camera control (press X to free it).
    glfwSetInputMode(window.getGLFWwindow(), GLFW_CURSOR, GLFW_CURSOR_DISABLED);

    flecs::entity player_entity = CreateEntity::load(world, "assets/MiekoEngine/style/entity/robot.json",
                                                     glm::vec3(static_cast<float>(playerX), playerGroundY + 0.1f,
                                                               static_cast<float>(playerZ)), "player");
    flecs::entity block_entity = CreateEntity::load(world, "assets/MiekoEngine/style/entity/block.json",
                                                    glm::vec3(static_cast<float>(blockX), blockGroundY + 1.0f,
                                                              static_cast<float>(blockZ)), "block");
    forceLoad();
    std::cout << "[setup] ShaderId=" << player_entity.has<ecs::ShaderId>()
            << " MeshHandle=" << player_entity.has<MeshHandle>()
            << " TextureComponent=" << player_entity.has<ecs::TextureComponent>()
            << " Transformation=" << player_entity.has<ecs::Transformation>() << "\n";
    std::cout << "[setup block] MultiTexture=" << block_entity.has<ecs::MultiTextureComponent>()
            << " MeshHandle=" << block_entity.has<MeshHandle>() << "\n";

    // Terrain wird um die Kamera gestreamt (Dichte-Funktion in loadChunks),
    // statt vorab als großes statisches Gitter zu laden.
    loadChunks();

    // Startbereich blockierend vorladen (Radius aus game.json, 0 = aus) —
    // verhindert Generierungs-Ruckler und leeres Terrain in den ersten Sekunden.
    //   waitForLoadedChunks(config_.preloadRadiusChunks);

    //--------------loading screen ---------------------
    std::atomic_bool isLoading{false};

    const SoundID ready_sound = Audio::load_sound("assets/audio/test.mp3");

    LoadingScreen screen("assets/textures/img.png",
                         "assets/textures/img_2.png",
                         window);

    using Clock = std::chrono::steady_clock;

    float timeTo80 = 0.0f;
    float timeAfterReady = 0.0f;
    bool waitingAt80 = false;
    std::atomic_bool loadingFinished{false};

    auto lastFrame = Clock::now();
    const auto chunkLoadingStart = Clock::now();

    std::uint8_t areChunksReadyCount{0};
    screen.loadingScreen(
        [&] {
            return !loadingFinished.load();
        },
        [&] {
            const auto now = Clock::now();
            const float dt = std::chrono::duration<float>(now - lastFrame).count();
            lastFrame = now;

            // setUpWorld läuft vor startUpdateLoop(). Während des Ladebildschirms
            // übernehmen wir deshalb die Updates hier selbst und geben das echte
            // Frame-Delta weiter.

            manageUpdate(dt);
            const int camCX = static_cast<int>(std::floor(camera.Position.x / CHUNK_SIZE));
            const int camCZ = static_cast<int>(std::floor(camera.Position.z / CHUNK_SIZE));
            render::flushChunkGpuUploads(gpuUploadBudgetBytes_, camCX, camCZ);


            if (areStreamedChunksReady()) {
                ++areChunksReadyCount;
            } else {
                areChunksReadyCount = 0;
            }
            if (areChunksReadyCount >= 6) {
                if (isLoading.exchange(false)) {
                    const float loadSeconds =
                            std::chrono::duration<float>(Clock::now() - chunkLoadingStart).count();
                    Audio::play_sound(ready_sound, false);
                    std::cout << "[LoadingScreen] chunks ready after "
                            << loadSeconds << " seconds\n";
                }
            }

            auto ease = [](float t) {
                t = std::clamp(t, 0.0f, 1.0f);
                return t * t * (3.0f - 2.0f * t);
            };

            float progress;

            if (!waitingAt80) {
                timeTo80 = std::min(timeTo80 + dt, 4.0f);
                const float t = timeTo80 / 4.0f;
                progress = 0.8f * ease(t);

                if (t >= 1.0f) {
                    waitingAt80 = true;
                    progress = 0.8f;
                }
            } else if (isLoading.load()) {
                progress = 0.8f; // wartet, solange noch geladen wird
            } else {
                timeAfterReady = std::min(timeAfterReady + dt, 0.6f);
                const float t = timeAfterReady / 0.6f;
                progress = 0.8f + 0.2f * ease(t);

                if (t >= 1.0f) {
                    progress = 1.0f;
                    loadingFinished.store(true);
                }
            }

            return LoadingScreenBar{progress, 0.9f};
        }
    );
}

void flecsSystemTest::loadChunks() {
    // Nur diese drei Blöcke existieren (assets/MiekoEngine/blocks). Weitere
    // anzulegen bringt ohne neue Texturen nichts: die "color" im Block-JSON färbt
    // nur das Fern-LOD ein — ein "Schnee"-Block mit smooth_stone.png wäre nah grau
    // und fern weiß. Also die drei nach Tiefe UND Hangneigung verteilen.
    const int grassId = blockLib_.getBlock("grass");
    const int dirtId = blockLib_.getBlock("dirt");
    const int stoneId = blockLib_.getBlock("stone");

    // Generierung selbst in TestTerrain.h (engine-frei, dadurch standalone prüfbar);
    // hier nur das Mapping abstraktes Material -> BlockId dieser Welt.
    setTerrain(TerrainDensityFn(
        [grassId, dirtId, stoneId](int wx, int wy, int wz, int step) -> DensitySample {
            const testterrain::Sample s = testterrain::sampleAt(wx, wy, wz, step);
            int id = stoneId;
            switch (s.material) {
                case testterrain::Material::Grass: id = grassId;
                    break;
                case testterrain::Material::Dirt: id = dirtId;
                    break;
                case testterrain::Material::Stone: id = stoneId;
                    break;
            }
            return DensitySample{s.density, static_cast<BlockId>(id)};
        }));
}

void flecsSystemTest::reload() {
    // Full chunk reload: drop every chunk; streaming regenerates them around the camera.
    chunkManager_.clearAll();
    std::cout << "[reload] clearing chunks; streaming will regenerate them\n";
}

void flecsSystemTest::onUpdate(float deltaTime) {
    WorldBase::onUpdate(deltaTime);

    if (inputManager.isKeyPressed(GLFW_KEY_UP)) {
        globalLodLevel_++;
        std::cout << "preeesed" << globalLodLevel_;
    }
    if (inputManager.isKeyPressed(GLFW_KEY_DOWN)) {
        globalLodLevel_--;
        std::cout << "preeesed" << globalLodLevel_;
    }
}

void flecsSystemTest::onRender(double deltaTime) {
    // Rendering läuft über WorldBase::manageRender() → flecs RenderSystem
}
