//
// Created by Konstantin on 20.05.2026.
//

#include "flecsSystemTest.h"

#include "Resources/CreateEntity.h"
#include <iostream>
#include <Ecs/EcsComponents.h>
#include "Resources/MeshLibrary.h"

#include "FastNoiseLite.h"

// Paritätstest (Migrations-Schritt 7, temporär): erzwingt fillChunkFromDensity
// mit Gitter 1 und vergleicht jeden Chunk voxelweise gegen die alte manuelle
// Nahband-Logik. Abweichungen erscheinen als "[parity]"-Zeilen in der Konsole.
// GRÜN GELAUFEN (User-Abnahme) — aus; Hook fliegt im Cleanup ganz raus.
static constexpr bool kDensityParityCheck = false;

flecsSystemTest::flecsSystemTest(Window &window) : TerrainWorld(window), player(nullptr) {
}

flecsSystemTest::~flecsSystemTest() = default;

void flecsSystemTest::setUpWorld() {
    TerrainWorld::setUpWorld();

    // Über dem Terrain spawnen (die Chunks sind komplett solide gefüllt, y 0..CHUNK_SIZE).
    // Bei (0,0,20) säße die Kamera im Stein → Himmel verdeckt. Hoch genug für freie Sicht.
    camera.Position = glm::vec3(8.0f, 40.0f, 20.0f);

    // Start with the cursor captured for FPS-style camera control (press X to free it).
    glfwSetInputMode(window.getGLFWwindow(), GLFW_CURSOR, GLFW_CURSOR_DISABLED);

    flecs::entity player_entity = CreateEntity::load(world, "assets/MiekoEngine/style/entity/player.json",
                                                     glm::vec3(0, 40, 0));
    flecs::entity block_entity = CreateEntity::load(world, "assets/MiekoEngine/style/entity/block.json",
                                                    glm::vec3(3, 0, 0));
    forceLoad();
    std::cout << "[setup] ShaderId=" << player_entity.has<ecs::ShaderId>()
            << " MeshHandle=" << player_entity.has<MeshHandle>()
            << " TextureComponent=" << player_entity.has<ecs::TextureComponent>()
            << " Transformation=" << player_entity.has<ecs::Transformation>() << "\n";
    std::cout << "[setup block] MultiTexture=" << block_entity.has<ecs::MultiTextureComponent>()
            << " MeshHandle=" << block_entity.has<MeshHandle>() << "\n";

    // Flat-stone terrain is now streamed around the camera (see chunkGen_ below),
    // instead of loading a huge static grid up front.
    loadChunks();

    // Startbereich blockierend vorladen (Radius aus game.json, 0 = aus) —
    // verhindert Generierungs-Ruckler und leeres Terrain in den ersten Sekunden.
    waitForLoadedChunks(config_.preloadRadiusChunks);
}
void flecsSystemTest::loadChunks() {
    int grasId  = blockLib_.getBlock("grass");
    int erdeId  = blockLib_.getBlock("dirt");
    int steinId = blockLib_.getBlock("stone");

    FastNoiseLite noise;
    noise.SetNoiseType(FastNoiseLite::NoiseType_OpenSimplex2S);
    noise.SetSeed(1337111);
    noise.SetFrequency(0.01);

    FastNoiseLite caveNoise;
    caveNoise.SetNoiseType(FastNoiseLite::NoiseType_OpenSimplex2S);
    caveNoise.SetSeed(1337222);
    caveNoise.SetFrequency(0.05);

    if constexpr (kUseUnifiedDensity) {
        // EINE Quelle für alles (Density-Pyramide): Nahband-Voxel und Fernband-
        // Meshes stammen aus derselben Dichtefunktion — Schichten, Höhlen und
        // Fernhöhen stimmen per Konstruktion überein.
        // step-Vertrag (Band-Limiting): bei step <= 2 liegt das oberste Unter-
        // Oberflächen-Sample von densityColumn in der nie gecarvten 3-Block-
        // Deckschicht (Scan kann nicht durch eine Höhle fallen); bei grobem
        // step MÜSSEN die Höhlen wegbleiben, sonst reißt der Fern-Scan Löcher
        // in die Höhen. Fernband nutzt praktisch nur step 8/16 → immer aktiv.
        setTerrain(TerrainDensityFn(
            [noise, caveNoise, grasId, erdeId, steinId](int wx, int wy, int wz,
                                                        int step) -> DensitySample {
                const float n = noise.GetNoise(static_cast<float>(wx),
                                               static_cast<float>(wz));
                const int   h = static_cast<int>((n + 1.f) * CHUNK_HEIGHT / 4);
                float density = static_cast<float>(h - wy); // > 0 unter der Oberfläche
                if (step <= 2 && density > 0.f && wy < h - 3 &&
                    caveNoise.GetNoise(static_cast<float>(wx),
                                       static_cast<float>(wy),
                                       static_cast<float>(wz)) > 0.6f)
                    density = -1.f; // Höhle (nur voll aufgelöst)

                BlockId hint;
                if      (wy == h - 1) hint = static_cast<BlockId>(grasId);
                else if (wy >= h - 4) hint = static_cast<BlockId>(erdeId);
                else                  hint = static_cast<BlockId>(steinId);
                return DensitySample{density, hint};
            }));

        if (kDensityParityCheck) {
            // Referenz = die alte manuelle Nahband-Logik — h LOKAL aus noise
            // berechnen (heightGen_ ist im Dichte-Modus bewusst leer!).
            auto altGen = [noise, caveNoise, grasId, erdeId, steinId](Chunk& chunk) {
                const int bx = chunk.getChunkX() * CHUNK_SIZE;
                const int bz = chunk.getChunkZ() * CHUNK_SIZE;
                for (int x = 0; x < CHUNK_SIZE; ++x) {
                    for (int z = 0; z < CHUNK_SIZE; ++z) {
                        const float n = noise.GetNoise(static_cast<float>(bx + x),
                                                       static_cast<float>(bz + z));
                        const int h = std::min(
                            static_cast<int>((n + 1.f) * CHUNK_HEIGHT / 4), CHUNK_HEIGHT);
                        for (int y = 0; y < h; ++y) {
                            if (y < h - 3 &&
                                caveNoise.GetNoise(static_cast<float>(bx + x),
                                                   static_cast<float>(y),
                                                   static_cast<float>(bz + z)) > 0.6f)
                                continue; // Luft (Höhle)
                            BlockId id;
                            if      (y == h - 1) id = static_cast<BlockId>(grasId);
                            else if (y >= h - 4) id = static_cast<BlockId>(erdeId);
                            else                 id = static_cast<BlockId>(steinId);
                            chunk.setBlock(x, y, z, id);
                        }
                    }
                }
            };
            chunkGen_ = [this, altGen](Chunk& chunk) {
                fillChunkFromDensity(chunk, densityFn_, 1); // exakter Pfad erzwungen
                Chunk ref(chunk.getChunkX(), chunk.getChunkZ());
                altGen(ref);
                int diffs = 0;
                for (int x = 0; x < CHUNK_SIZE; ++x)
                    for (int z = 0; z < CHUNK_SIZE; ++z)
                        for (int y = 0; y < CHUNK_HEIGHT; ++y)
                            if (chunk.getBlock(x, y, z) != ref.getBlock(x, y, z) &&
                                diffs++ == 0)
                                std::cout << "[parity] chunk(" << chunk.getChunkX()
                                          << "," << chunk.getChunkZ() << ") @(" << x
                                          << "," << y << "," << z << ") density="
                                          << chunk.getBlock(x, y, z)
                                          << " alt=" << ref.getBlock(x, y, z) << "\n";
                if (diffs)
                    std::cout << "[parity] chunk(" << chunk.getChunkX() << ","
                              << chunk.getChunkZ() << ") gesamt: " << diffs
                              << " Abweichungen\n";
            };
        }
    } else {
        // 1) Fernband + Oberflächen-Vertrag: oben Gras, Flanken/darunter Stein.
        //    (side = erdeId, falls dir braune Berghänge in der Ferne lieber sind.)
        setTerrain([noise, grasId, steinId](int wx, int wz) {
            float wert = noise.GetNoise(static_cast<float>(wx), static_cast<float>(wz));
            int height = static_cast<int>((wert + 1.f) * CHUNK_HEIGHT / 4);
            return ColumnSample{height,
                                static_cast<BlockId>(grasId),
                                static_cast<BlockId>(steinId)};
        });

        // 2) Nahband: Schichten + Höhlen (Block weglassen = Luft, ID 0).
        chunkGen_ = [this, grasId, erdeId, steinId, caveNoise](Chunk& chunk) {
            const int bx = chunk.getChunkX() * CHUNK_SIZE;
            const int bz = chunk.getChunkZ() * CHUNK_SIZE;
            for (int x = 0; x < CHUNK_SIZE; ++x) {
                for (int z = 0; z < CHUNK_SIZE; ++z) {
                    const int h = std::min(heightGen_(bx + x, bz + z).height, CHUNK_HEIGHT);
                    for (int y = 0; y < h; ++y) {
                        // Höhlen nur unterhalb der Deckschicht carven, damit die
                        // Oberfläche zum Fernband passt.
                        if (y < h - 3 &&
                            caveNoise.GetNoise(static_cast<float>(bx + x),
                                               static_cast<float>(y),
                                               static_cast<float>(bz + z)) > 0.6f)
                            continue; // Luft

                        BlockId id;
                        if      (y == h - 1) id = static_cast<BlockId>(grasId);
                        else if (y >= h - 4) id = static_cast<BlockId>(erdeId);
                        else                 id = static_cast<BlockId>(steinId);
                        chunk.setBlock(x, y, z, id);
                    }
                }
            }
        };
    }
}

void flecsSystemTest::reload() {
    // Full chunk reload: drop every chunk; streaming regenerates them around the camera.
    chunkManager_.clearAll();
    std::cout << "[reload] clearing chunks; streaming will regenerate them\n";
}

void flecsSystemTest::onUpdate(float deltaTime) {
    if (inputManager.isKeyPressed(GLFW_KEY_UP)) {
        globalLodLevel_++;
        std::cout << "preeesed" << globalLodLevel_;
    }
    if (inputManager.isKeyPressed(GLFW_KEY_DOWN)) {
        globalLodLevel_--;
        std::cout << "preeesed" << globalLodLevel_;
    }

    /*
        assert(player && "Player not initialized — setUpWorld() must be called first");

        previousPlayerPosition = ecs_datenbank.transforms.get(player->player_entity()).position;




        player->update(deltaTime, inputManager);

        camera.update(deltaTime, inputManager, ecs_datenbank);

        for (const auto& ability : player->abilities()) {
            ability->updateAbility(deltaTime, renderSnapShot.getWriteBuffer());
        }
    */
}

void flecsSystemTest::onRender(double deltaTime) {
    // Rendering läuft über WorldBase::manageRender() → flecs RenderSystem
}
