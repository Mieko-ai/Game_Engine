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


    // Über dem Terrain spawnen. Gemessen über eine Kachel: Boden p50 33, p99 68,
    // Maximum 117 (Turmspitzen); Inseln liegen bei y 104..116. y = 85 sitzt über
    // dem Gelände, unter den Inseln, und lässt die Türme aufragen.
    camera.Position = glm::vec3(8.0f, 85.0f, 20.0f);

    // Start with the cursor captured for FPS-style camera control (press X to free it).
    glfwSetInputMode(window.getGLFWwindow(), GLFW_CURSOR, GLFW_CURSOR_DISABLED);

    flecs::entity player_entity = CreateEntity::load(world, "assets/MiekoEngine/style/entity/player.json",
                                                     glm::vec3(20, 80, 0), "player");
    flecs::entity block_entity = CreateEntity::load(world, "assets/MiekoEngine/style/entity/block.json",
                                                    glm::vec3(20, 80, 0), "block");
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
}
void flecsSystemTest::loadChunks()
{
    // Nur diese drei Blöcke existieren (assets/MiekoEngine/blocks). Weitere
    // anzulegen bringt ohne neue Texturen nichts: die "color" im Block-JSON färbt
    // nur das Fern-LOD ein — ein "Schnee"-Block mit smooth_stone.png wäre nah grau
    // und fern weiß. Also die drei nach Tiefe UND Hangneigung verteilen.
    const int grassId = blockLib_.getBlock("grass");
    const int dirtId  = blockLib_.getBlock("dirt");
    const int stoneId = blockLib_.getBlock("stone");

    // Generierung selbst in TestTerrain.h (engine-frei, dadurch standalone prüfbar);
    // hier nur das Mapping abstraktes Material -> BlockId dieser Welt.
    setTerrain(TerrainDensityFn(
        [grassId, dirtId, stoneId](int wx, int wy, int wz, int step) -> DensitySample {
            const testterrain::Sample s = testterrain::sampleAt(wx, wy, wz, step);
            int id = stoneId;
            switch (s.material) {
                case testterrain::Material::Grass: id = grassId; break;
                case testterrain::Material::Dirt:  id = dirtId;  break;
                case testterrain::Material::Stone: id = stoneId; break;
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
