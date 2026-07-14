//
// Created by Konstantin on 18.05.2026.
//

#include "WorldBase.h"

#include "render/GpuUploader.h"
#include "render/DrawStats.h"
#include "render/RegionMeshStore.h"

#include <cmath>
#include <fstream>
#include <iostream>
#include <sstream>

#include "ecs/ecs_gravity.h"


WorldBase::WorldBase(Window &window) : ecs_datenbank(), window(window), inputManager(window){
    }


void WorldBase::startUpdateLoop() {
    updateLoop = std::make_unique<GameLoop>(this);
    updateLoop->start();
}


void WorldBase::setUpWorld() {
    camera = Camera(glm::vec3(0, 0, 20));

    // Spiel-Konfiguration ZUERST — Far-Plane, Fog, Streaming und Layer-Distanzen
    // leiten sich daraus ab. Datei fehlt/kaputt ⇒ Defaults, Spiel läuft weiter.
    config_ = game::GameConfig::load("assets/MiekoEngine/config/game.json");
    renderDistanceChunks_  = config_.renderDistanceChunks;
    fullVoxelRadiusChunks_ = config_.fullVoxelRadiusChunks;
    chunkManager_.setLodBands(config_.lodBands);

    // Pro Layer: maxDistanceChunks → "ab welchem LOD unsichtbar" (auf die Start-
    // distanz des nächsten LOD-Bands gesnappt — der Mesher kennt nur das LOD).
    {
        std::array<int8_t, 16> cullFromLod;
        cullFromLod.fill(-1);
        const int bandStart[7] = {0,
                                  config_.lodBands[0] + 1,   // LOD 1
                                  config_.lodBands[1] + 1,   // LOD 3
                                  config_.lodBands[2] + 1,   // LOD 4
                                  config_.lodBands[3] + 1,   // LOD 5
                                  config_.lodBands[4] + 1,   // LOD 6
                                  fullVoxelRadiusChunks_ + 25}; // LOD 7 (Fern-Zone)
        const int8_t bandLod[7] = {0, 1, 3, 4, 5, 6, 7};
        for (size_t i = 0; i < config_.layers.size() && i < cullFromLod.size(); ++i) {
            const int maxDist = config_.layers[i].maxDistanceChunks;
            if (maxDist < 0) continue;
            for (int b = 0; b < 7; ++b)
                if (bandStart[b] > maxDist) { cullFromLod[i] = bandLod[b]; break; }
        }
        std::vector<std::string> names;
        names.reserve(config_.layers.size());
        for (const auto& l : config_.layers) names.push_back(l.name);
        blockLib_.setLayerConfig(names, cullFromLod);
    }

    // Far plane an die Render Distance koppeln, damit Chunks bis zum Rand sichtbar
    // bleiben (+2 Chunks Reserve, *1.5 für die Diagonale).
    window.setFarPlane((renderDistanceChunks_ + 2) * CHUNK_SIZE * 1.5f);
    glfwSetInputMode(window.getGLFWwindow(), GLFW_CURSOR, GLFW_CURSOR_DISABLED);

    addPlugin(std::make_unique<update::ecs_rendersnapshot>(renderSnapShot));
    addPlugin(std::make_unique<ecs_gravity>());

    Loaderloop::setBlockLib(&blockLib_);
    // Zeigt auf das Member selbst: setTerrain() darf auch NACH setUpWorld laufen
    // (Welten rufen erst die Basis, dann loadChunks o. Ä.).
    Loaderloop::setColumnSampler(&heightGen_);
    Loaderloop::setDensitySampler(&densityFn_);
    render::RegionMeshStore::setEnabled(kUseRegionRendering);
    // VOR dem ersten Pool-Upload setzen (bestimmt das Pool-VAO-Layout).
    render::RegionMeshStore::setFarPoolMDI(kUseFarPoolMDI);

    // Skybox laden (GL-Thread). Quelle aktuell aus skybox.json; später code-generiert.
    JsonSkyboxSource skySrc("assets/MiekoEngine/skybox/skybox.json");
    skybox_.init(skySrc);
}


WorldBase::~WorldBase() {
    if (updateLoop) {
        updateLoop->stop();
        updateLoop.reset();
    }
}

void WorldBase::requestStop() {
    if (updateLoop) updateLoop->requestStop();
}

void WorldBase::waitForStop() {
    if (updateLoop) updateLoop->waitForStop();
}

void WorldBase::stop() {
    requestStop();
    waitForStop();
}

void WorldBase::forceLoad() {
    Loaderloop::waitUntilDone();
    Loaderloop::take_ready_cpu(readyCpuResults_);
    chunkManager_.commitChunkResults(readyCpuResults_);
    for (const auto& data : readyCpuResults_) {
        if (data.chunkResult.has_value()) continue;
        EntityLoader loader;
        loader.commitToWorld(data, world);
    }
    readyCpuResults_.clear();
}

// Blockierendes Start-Preload (preloadRadiusChunks aus game.json): generiert,
// mesht und lädt den Startbereich komplett, BEVOR der Update-Loop startet —
// keine Generierungs-Ruckler in den ersten Sekunden. Läuft auf dem Setup-/
// Main-Thread: der Update-Thread existiert noch nicht (chunkManager_ exklusiv),
// und der GL-Kontext ist hier current (setUpWorld macht bereits GL-Aufrufe).
// ACHTUNG: nicht vom detachten World-Switch-Thread aufrufen (kein GL-Kontext).
void WorldBase::waitForLoadedChunks(int radiusChunks) {
    const int fullR  = std::min(fullVoxelRadiusChunks_, renderDistanceChunks_);
    const int radius = std::min(radiusChunks, fullR);
    if (radius <= 0 || (!densityFn_ && !chunkGen_)) return;

    const int camCX = static_cast<int>(std::floor(camera.Position.x / CHUNK_SIZE));
    const int camCZ = static_cast<int>(std::floor(camera.Position.z / CHUNK_SIZE));
    const int total = (2 * radius + 1) * (2 * radius + 1);
    int requested = 0;

    for (;;) {
        // Schubweise anfordern; 512 = Loader-In-Flight-Cap. Im Dichte-Pfad
        // generieren die Worker PARALLEL (waitUntilDone wartet auch darauf) —
        // deutlich schnellerer Start als der frühere Update-Thread-Fill.
        const int neu = densityFn_
            ? chunkManager_.streamAroundGenerate(camCX, camCZ, radius, 512,
                                                 config_.densityLattice)
            : chunkManager_.streamAround(camCX, camCZ, radius, 512, chunkGen_);
        Loaderloop::waitUntilDone();
        updateLoader();
        chunkManager_.checkDirtyChunks(camCX, camCZ); // Cap-Überlauf/Nachbar-Dirty sofort nachreichen
        requested += neu;
        if (neu > 0)
            std::cout << "[preload] " << std::min(requested, total) << "/" << total
                      << " Chunks generiert" << std::endl;
        if (neu == 0) break; // Radius vollständig angefordert und committed
    }
    // Dirty-Nachzügler ausmeshen (markNeighborsDirty beim Befüllen + Cap-Überlauf).
    // Leerlauf-Pässe sind praktisch gratis (waitUntilDone kehrt sofort zurück).
    for (int pass = 0; pass < 8; ++pass) {
        Loaderloop::waitUntilDone();
        updateLoader();
        chunkManager_.checkDirtyChunks(camCX, camCZ);
    }
    // Alles VOR Frame 1 auf die GPU (Budget 0 = unbudgetiert, drainen komplett).
    render::flushGpuUploads(0, camCX, camCZ);
    std::cout << "[preload] fertig - Startbereich steht." << std::endl;
}

void WorldBase::updateLoader() {
    Loaderloop::take_ready_cpu(readyCpuResults_);
    chunkManager_.commitChunkResults(readyCpuResults_);
    for (const auto& data : readyCpuResults_) {
        if (data.chunkResult.has_value()) continue;
        EntityLoader loader;
        loader.commitToWorld(data, world);
    }
    readyCpuResults_.clear();
    // LOD-/Dirty-Scans laufen NICHT mehr hier: manageUpdate sliced sie über die
    // Ticks (updateTick_), das Preload ruft checkDirtyChunks explizit.
}

void WorldBase::onUpdate(float deltaTime) {

}

void WorldBase::onRender(double deltaTime) {

}

void WorldBase::reload() {
    // Default reload: re-mesh all existing chunks. Worlds with their own scene
    // setup (e.g. flecsSystemTest) override this to fully reload the chunk scene.
    chunkManager_.rebuildAll();
}

void WorldBase::setTerrain(TerrainColumnFn fn) {
    heightGen_ = std::move(fn);
    chunkGen_  = [this](Chunk& chunk) { fillChunkFromColumns(chunk, heightGen_); };
}





void WorldBase::fillChunkFromColumns(Chunk& chunk, const TerrainColumnFn& col) {
    const int baseX = chunk.getChunkX() * CHUNK_SIZE;
    const int baseZ = chunk.getChunkZ() * CHUNK_SIZE;
    for (int x = 0; x < CHUNK_SIZE; ++x) {
        for (int z = 0; z < CHUNK_SIZE; ++z) {
            const ColumnSample s = col(baseX + x, baseZ + z);
            const int h = std::min(std::max(s.height, 0), CHUNK_HEIGHT);
            if (h <= 0) continue;
            const BlockId side = s.side ? s.side : s.top;
            for (int y = 0; y < h; ++y)
                chunk.setBlock(x, y, z, y == h - 1 ? s.top : side);
        }
    }
}

void WorldBase::setTerrain(TerrainDensityFn fn) {
    densityFn_ = std::move(fn);
    chunkGen_  = [this](Chunk& chunk) {
        fillChunkFromDensity(chunk, densityFn_, config_.densityLattice);
    };
}

// Dünner Wrapper über densityFillBlocks (TerrainSource.h) — der Kern ist
// Chunk-frei, damit die Loader-Worker die Generierung direkt ausführen können
// (requestChunkGenerate). Dieser Wrapper läuft nur noch im Legacy-/Paritäts-
// Pfad auf dem Update-Thread; die Umschaufel-Kosten sind dort egal.
void WorldBase::fillChunkFromDensity(Chunk& chunk, const TerrainDensityFn& fn, int lattice) {
    std::vector<BlockId> blocks(
        static_cast<size_t>(CHUNK_SIZE) * CHUNK_SIZE * CHUNK_HEIGHT, 0);
    densityFillBlocks(blocks, chunk.getChunkX(), chunk.getChunkZ(), fn, lattice);
    for (int y = 0; y < CHUNK_HEIGHT; ++y)
        for (int z = 0; z < CHUNK_SIZE; ++z)
            for (int x = 0; x < CHUNK_SIZE; ++x) {
                const BlockId b = blocks[static_cast<size_t>(y) * CHUNK_SIZE * CHUNK_SIZE
                                         + static_cast<size_t>(z) * CHUNK_SIZE + x];
                if (b) chunk.setBlock(x, y, z, b);
            }
}

void WorldBase::manageUpdate(float deltaTime) {
    inputManager.processInput();

    // R: reload — regenerate all chunk meshes / reload the chunk scene.
    if (inputManager.isKeyPressed(GLFW_KEY_R))
        reload();

    


    // Camera only reacts to input while the mouse is captured (toggle with X).
    camera.setMovable(!mouseFree_.load(std::memory_order_relaxed));
    camera.update(deltaTime, inputManager, ecs_datenbank);


    onUpdate(deltaTime);
    world.progress(deltaTime);
    updateLoader();

    // Kamerafolgendes Streaming (Update-Thread), zweistufig (Phase 2):
    //  - Nahband [0, fullR]: volle Voxel-Chunks (Edits/greedy), wie bisher.
    //  - Fernband (fullR, renderDistance]: Heightmap-Tiles ohne Blockdaten.
    // fullR >= renderDistance ⇒ Fernband aus ⇒ exakt altes Verhalten (Paritäts-Toggle).
    int camCX = static_cast<int>(std::floor(camera.Position.x / CHUNK_SIZE));
    int camCZ = static_cast<int>(std::floor(camera.Position.z / CHUNK_SIZE));
    const int fullR = std::min(fullVoxelRadiusChunks_, renderDistanceChunks_);

    // Tick-Slicing: die drei O(N)-Vollscans über chunks_ (LOD-Wechsel, Dirty,
    // Unload) laufen je nur jeden 3. Tick, der O(r²)-Streaming-Ringscan jeden 2.
    // Bei 120 Hz kostet das max. ~17 ms Zusatzlatenz (unmerklich), spart bei
    // großen Radien aber Millionen Hash-Probes pro Sekunde auf dem Update-Thread.
    ++updateTick_;
    if (updateTick_ % 3 == 0) chunkManager_.updateChunkLods(camCX, camCZ);
    if (updateTick_ % 3 == 1) chunkManager_.checkDirtyChunks(camCX, camCZ);

    // Bewegungs-Prefetch: Stream-Zentrum in Flugrichtung vorziehen, damit die
    // Chunks VOR dem Spieler entstehen statt unter ihm aufzuploppen. Offset aus
    // der Tick-Velocity, hart geklemmt (±kPrefetchMaxChunks); der Unload-Radius
    // unten ist um denselben Betrag erweitert, sonst entlüde er die
    // vorgezogenen Chunks sofort wieder.
    glm::vec3 camVel(0.f);
    if (deltaTime > 0.f) camVel = (camera.Position - prevCamPos_) / deltaTime;
    prevCamPos_ = camera.Position;
    auto prefetchOff = [](float v) {
        const int off = static_cast<int>(std::lround(v * kPrefetchSeconds / CHUNK_SIZE));
        return std::clamp(off, -kPrefetchMaxChunks, kPrefetchMaxChunks);
    };
    const int scx = camCX + prefetchOff(camVel.x);
    const int scz = camCZ + prefetchOff(camVel.z);

    if (updateTick_ % 2 == 0) {
        if (densityFn_)
            // Worker-Generierung: Fill läuft auf den Loader-Threads (high-prio,
            // überholt Fern-Region-Builds) — hier nur noch Ring-Scan + Requests.
            chunkManager_.streamAroundGenerate(scx, scz, fullR,
                                               streamBudgetPerTick_, config_.densityLattice);
        else if (chunkGen_)
            chunkManager_.streamAround(scx, scz, fullR,
                                       streamBudgetPerTick_, chunkGen_);
    }
    if (updateTick_ % 3 == 2)
        chunkManager_.unloadDistantChunks(
            camCX, camCZ,
            std::min(fullR + 2 + kPrefetchMaxChunks, renderDistanceChunks_));

    if ((heightGen_ || densityFn_) && fullR < renderDistanceChunks_) {
        // Fern-Regionen (Phase 3) nur, wenn der Region-Pfad an ist UND das Fernband
        // über den Chunk-Tile-Ring hinausreicht (D6; sonst exakt Phase-2-Verhalten).
        const bool regionFar = kUseFarRegionTiles && render::RegionMeshStore::enabled() &&
                               ChunkManager::farChunkRadius(fullR) < renderDistanceChunks_;
        chunkManager_.setRegionFarActive(regionFar);

        chunkManager_.streamFarAround(camCX, camCZ, fullR, renderDistanceChunks_,
                                      farStreamBudgetPerTick_);
        if (regionFar)
            chunkManager_.streamFarRegionsAround(camCX, camCZ, fullR,
                                                 renderDistanceChunks_, 24);

        ++farTick_;
        if (farTick_ % 4 == 0)
            chunkManager_.updateFarTiles(camCX, camCZ, fullR, renderDistanceChunks_, 128);
        if (regionFar && farTick_ % 4 == 2) // versetzt: nie beide Sweeps im selben Tick
            chunkManager_.updateFarRegions(camCX, camCZ, fullR, renderDistanceChunks_, 32);
    }


}


void WorldBase::manageRender(double deltaTime) {
    inputManager.pollFromMainThread();



    // Draw-Call-Statistik: Vorher/Nachher-Messung fürs Region-Batching (Phase 1).
    drawstats::beginFrame();
    static unsigned statsFrame = 0;
    if (++statsFrame % 300 == 0) {
        std::ostringstream line;
        line << "[drawstats] drawCalls=" << drawstats::lastDrawCalls
             << " subDraws=" << drawstats::lastSubDraws
             << " occlQueries=" << drawstats::lastOcclQueries
             << " regions=" << render::RegionMeshStore::regions().size()
             << " regionGpuMB=" << (render::RegionMeshStore::gpuBytes() / (1024.0 * 1024.0))
             << " nearChunks=" << chunkManager_.statNearChunks_.load(std::memory_order_relaxed)
             << " farTiles=" << chunkManager_.statFarTiles_.load(std::memory_order_relaxed)
             << " farRegions=" << chunkManager_.statFarRegions_.load(std::memory_order_relaxed)
             << " farRegionDraws=" << drawstats::lastFarRegionDraws;
        // Konsolen-Ausgabe bewusst aus; der Datei-Log bleibt an — drawstats.log
        // ist die Mess-Grundlage für Optimierungs-/Regressions-Verifikation.
        // std::cout << line.str() << std::endl;
        static std::ofstream statsLog("drawstats.log", std::ios::trunc);
        if (statsLog) statsLog << line.str() << std::endl;
    }

    // X: toggle mouse capture / camera control. GLFW cursor calls must run on the
    // main (render) thread, so the edge is detected here.
    GLFWwindow* glfwWin = window.getGLFWwindow();
    bool xNow = glfwGetKey(glfwWin, GLFW_KEY_X) == GLFW_PRESS;
    if (xNow && !xPrevRaw_) {
        bool free = !mouseFree_.load(std::memory_order_relaxed);
        mouseFree_.store(free, std::memory_order_relaxed);
        glfwSetInputMode(glfwWin, GLFW_CURSOR,
                         free ? GLFW_CURSOR_NORMAL : GLFW_CURSOR_DISABLED);
        inputManager.resetMouseDelta(); // avoid a camera jump on re-capture
    }
    xPrevRaw_ = xNow;

    // O: Occlusion-Culling an/aus (Diagnose — verschwinden Löcher mit O, sind es
    // Verdeckungs- und keine Streaming-Fehler).
    bool oNow = glfwGetKey(glfwWin, GLFW_KEY_O) == GLFW_PRESS;
    if (oNow && !oPrevRaw_) {
        bool on = !occlusionEnabled_.load(std::memory_order_relaxed);
        occlusionEnabled_.store(on, std::memory_order_relaxed);
        std::cout << "[occlusion] " << (on ? "an" : "aus") << std::endl;
    }
    oPrevRaw_ = oNow;

    // Upload-Budget: kameranahe Chunks zuerst. Kameraposition aus dem Snapshot-View
    // (render-thread-safe, dieselbe Quelle wie drawChunks).
    {
        const glm::mat4 view   = camera.GetViewMatrixFromSnapshot();
        const glm::vec3 camPos = glm::vec3(glm::inverse(view)[3]);
        const int camCX = static_cast<int>(std::floor(camPos.x / CHUNK_SIZE));
        const int camCZ = static_cast<int>(std::floor(camPos.z / CHUNK_SIZE));
        render::flushGpuUploads(gpuUploadBudgetBytes_, camCX, camCZ);
    }
    RenderSnapshot snap = renderSnapShot.getSnapshot();
    const render::FogParams fog = currentFog();
    // Skybox zuerst (Depth-Write aus) → Entities/Chunks zeichnen darüber.
    skybox_.draw(camera.GetViewMatrixFromSnapshot(), window.getProjektion());
    renderDrawEntitiesObjekt.draw(snap, camera, window, fog);
    // Queries nur fürs teure Voxel-Nahband; -1 = Occlusion aus (O-Toggle).
    const int occlR = occlusionEnabled_.load(std::memory_order_relaxed)
                          ? fullVoxelRadiusChunks_ : -1;
    chunkManager_.drawChunks(camera, window, blockLib_, renderDistanceChunks_, occlR, fog);
}




void WorldBase::addPlugin(std::unique_ptr<ME_Plugin> plugin) {
    plugin->onRegister(world);
    plugins.push_back(std::move(plugin));
}

