//
// Created by Konstantin on 20.05.2026.
//

#include "flecsSystemTest.h"

#include <iostream>

#include "../GreenFloraTerrain.h"

#include "LoadingScreen.h"
#include "render/GpuUploader.h"
#include "resources/Audio/Audio.h"

// Paritätstest (Migrations-Schritt 7, temporär): erzwingt fillChunkFromDensity
// mit Gitter 1 und vergleicht jeden Chunk voxelweise gegen die alte manuelle
// Nahband-Logik. Abweichungen erscheinen als "[parity]"-Zeilen in der Konsole.
// GRÜN GELAUFEN (User-Abnahme) — aus; Hook fliegt im Cleanup ganz raus.
static constexpr bool kDensityParityCheck = true;

flecsSystemTest::flecsSystemTest(Window &window) : TerrainWorld(window){
}

flecsSystemTest::~flecsSystemTest() = default;

void flecsSystemTest::setUpWorld() {
    TerrainWorld::setUpWorld();


    // Die Startposition liegt in der Mitte der fest verankerten Startinsel.
    const int playerX = 0;
    const int playerZ = 0;
    const float playerGroundY =
            static_cast<float>(greenFlora::groundSurfaceY(playerX, playerZ));
    camera.Position = glm::vec3(static_cast<float>(playerX),
                                playerGroundY + 48.0f,
                                static_cast<float>(playerZ));
    camera.setMovable(true);
    // Kamera zum Start leicht nach unten neigen, damit das Terrain sichtbar ist.
    camera.ProcessMouseMovement(0.0f, -250.0f);
    // Start with the cursor captured for FPS-style camera control (press X to free it).
    glfwSetInputMode(window.getGLFWwindow(), GLFW_CURSOR, GLFW_CURSOR_DISABLED);

    // TODO: Flecs-Objekte später hier aus einer eigenen Objekt-Palette erzeugen.

    // Terrain wird um die Kamera gestreamt (Dichte-Funktion in loadChunks),
    // statt vorab als großes statisches Gitter zu laden.
    loadChunks();

    // Startbereich blockierend vorladen (Radius aus game.json, 0 = aus) —
    // verhindert Generierungs-Ruckler und leeres Terrain in den ersten Sekunden.
    //   waitForLoadedChunks(config_.preloadRadiusChunks);

    //--------------loading screen ---------------------
    std::atomic_bool isLoading{false};

    const auto ready_sound = Audio::load_sound("assets/audio/test.mp3");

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
    // Greenflora nutzt für das ganze Terrain nur Stein. Weitere Blöcke können
    // später hier als eigene Palette-Regel ergänzt werden.
    const int stoneId = blockLib_.getBlock("stone");

    setTerrain(TerrainDensityFn(
        [stoneId](int wx, int wy, int wz, int step) -> DensitySample {
            const greenFlora::Sample sample = greenFlora::sampleAt(wx, wy, wz, step);
            return DensitySample{sample.density, static_cast<BlockId>(stoneId)};
        }));
}

void flecsSystemTest::reload() {
    // Laufende Worker abschließen, damit sich der Noise-Cache nicht ändert,
    // während ein Chunk ihn gerade liest.
    Loaderloop::waitUntilDone();
    updateLoader();

    greenFlora::reloadNoiseLayers();
    chunkManager_.clearAll();
    std::cout << "[reload] world configuration reloaded; chunks are regenerating\n";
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
