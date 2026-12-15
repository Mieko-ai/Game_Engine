#include "GreenFlora.h"

#include "GreenFloraBiom.h"
#include "GreenFloraTerrain.h"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iostream>

#include "render/GpuUploader.h"
#include "resources/Audio/Audio.h"
#include "testWorlds/LoadingScreen.h"

GreenFlora::GreenFlora(Window& window) : GreenFloraRuntime(window) {}

void GreenFlora::setUpWorld() {
    TerrainWorld::setUpWorld();

    const int playerX = 0;
    const int playerZ = 0;
    const float playerY = static_cast<float>(
        greenFlora::groundSurfaceY(playerX, playerZ)) + 2.0f;





    // BLOCKART DER GENERIERTEN WELT: alle Bloecke aus assets/MiekoEngine/blocks.
    // Welcher Block wo liegt, entscheidet GreenFloraBiom::getBlock.
    // Neuer Block: JSON anlegen, in GreenFloraBiom::Blocks und hier ergaenzen. Das Laden muss
    // hier passieren (GL-Thread), nicht im Callback (laeuft auf Worker-Threads).
    const auto loadBlock = [this](const char* name) {
        return static_cast<BlockId>(blockLib_.getBlock(name));
    };
    const GreenFloraBiom::Blocks blocks{
        loadBlock("stone"), loadBlock("stone_2"),
        loadBlock("dirt"),  loadBlock("dirt_2"),
        loadBlock("grass"), loadBlock("grass_2"),
        loadBlock("snow"),  loadBlock("snow_2"),
    };
    // KEINE TEILBLOECKE: setTerrain wird ohne Volumen-Rueckruf aufgerufen, das
    // Terrain besteht ausschliesslich aus Vollbloecken.
    setTerrain(
        TerrainDensityFn(
            [blocks](int wx, int wy, int wz, int step) -> DensitySample {
                const greenFlora::Sample sample =
                    greenFlora::sampleAt(wx, wy, wz, step);
                return DensitySample{sample.density,
                                     GreenFloraBiom::getBlock(blocks, sample, wx, wy, wz)};
            }));

    camera.Position = glm::vec3(
        static_cast<float>(playerX),
        playerY + 8.f,
        static_cast<float>(playerZ) + 18.f);
    camera.setMovable(true);
    camera.ProcessMouseMovement(0.f, -240.f);
    glfwSetInputMode(window.getGLFWwindow(), GLFW_CURSOR, GLFW_CURSOR_DISABLED);

    // TODO: Kein Objekt wird hier geladen. Bäume, Pflanzen und Felsen werden
    // später erst in loadObjectsForChunk für fertige Terrain-Chunks ergänzt.

        //--------------loading screen ---------------------
    std::atomic_bool isLoading{true};

    const auto ready_sound = Audio::load_sound("assets/audio/test.mp3");

    LoadingScreen screen("assets/textures/ladevorgang.png",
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


            // Für den Startbildschirm zählt nur der geladene Nahbereich um
            // die Kamera. Fern-Tiles und deren Uploads dürfen ihn nicht blockieren.
            const ChunkManager::LoadStatus status = chunkLoadStatus();
            const bool startAreaReady =
                status.expected > 0 && status.ready == status.expected;
            if (startAreaReady) {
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

    // Nach Terrain-Preload und Komponentenregistrierung erzeugen. So konkurriert
    // der glTF-Import nicht mit dem initialen Chunk-Aufbau.
    player_.initialize(world, inputManager, camera,
                       glm::vec3(static_cast<float>(playerX), playerY + 3,
                                 static_cast<float>(playerZ)),
                       chunkManager_);
}

void GreenFlora::onUpdate(float deltaTime) {
    player_.update(deltaTime);
    GreenFloraRuntime::onUpdate(deltaTime);
}

void GreenFlora::onRender(double deltaTime) {
    GreenFloraRuntime::onRender(deltaTime);
}
