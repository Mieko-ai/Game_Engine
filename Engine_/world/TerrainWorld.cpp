//
// TerrainWorld — Chunk-/Terrain-Schicht über WorldBase (siehe TerrainWorld.h).
// Code 1:1 aus WorldBase.cpp umgezogen (Aufräum-Refactor 2026-07-14); die
// Aufruf-Reihenfolge der Hooks entspricht exakt dem früheren Inline-Code.
//

#include "TerrainWorld.h"

#include "render/GpuUploader.h"
#include "render/DrawStats.h"
#include "render/RegionMeshStore.h"
#include "render/ReverseZ.h"
#ifdef GAME_DEV_LOD_COLORS
#include "core/DevelopmentTools.h"
#endif
#include "../loading/Loaderloop.h"

#include <cmath>
#include <fstream>
#include <iostream>
#include <sstream>



void TerrainWorld::setUpWorld() {
    // VOR dem Basis-Setup: der Block-Kollision den eigenen ChunkManager geben,
    // damit WorldBase die Kollisionssysteme mit gültigem Terrain registriert.
    collisionChunks_ = &chunkManager_; //Todo warum chunkmanager nutzten und nicht direkt collisionchunks vom world base?
    WorldBase::setUpWorld();

    // Spiel-Konfiguration ZUERST — Far-Plane, Fog, Streaming und Layer-Distanzen
    // leiten sich daraus ab. Datei fehlt/kaputt ⇒ Defaults, Spiel läuft weiter.
    config_ = game::GameConfig::load("assets/MiekoEngine/config/game.json");
    // setUpWorld laeuft noch auf dem Main-Thread mit aktuellem GL-Kontext,
    // bevor GameLoop den Update-Thread startet — hier ist swapInterval erlaubt.
    window.setVSync(config_.vsync);
    renderDistanceChunks_  = config_.renderDistanceChunks;
    fullVoxelRadiusChunks_ = config_.fullVoxelRadiusChunks;
    chunkManager_.setLodBands(config_.lodBands);
    chunkManager_.setDensityLattice(config_.densityLattice);
    chunkManager_.setTerrainCurvature(config_.terrainCurvature);
#ifdef GAME_DEV_LOD_COLORS
    development::chunkLodBands = config_.lodBands;
    development::chunkLodFullRadius = std::min(fullVoxelRadiusChunks_, renderDistanceChunks_);
    development::chunkLodRenderDistance = renderDistanceChunks_;
    development::chunkLodFarChunkBand = std::max(0, config_.farChunkBandChunks);
    development::chunkLodRegionFarEnabled = kUseFarRegionTiles && kUseRegionRendering;
#endif
    // Durchsatz-Regler (L5) aus game.json — ohne Rebuild justierbar.
    streamBudgetPerTick_  = config_.streamBudgetPerTick;
    gpuUploadBudgetBytes_ = static_cast<size_t>(config_.gpuUploadBudgetMB) * 1024 * 1024;
    // Nahband-Textur-Anti-Moiré (vor dem ersten Draw setzen; chunkSampler liest ihn).
    ChunkManager::setChunkTextureLodBias(config_.chunkTextureLodBias);
    // Spieler-Deltas persistieren: Bauten überleben Unload UND Neustart. Startet den
    // Save-Thread; das Herunterfahren erledigt der EditStore-Destruktor (Flush+Join).
    chunkManager_.editStore().init("saves/world");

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

    Loaderloop::setBlockLib(&blockLib_);
    // Zeigt auf das Member selbst: setTerrain() darf auch NACH setUpWorld laufen
    // (Welten rufen erst die Basis, dann loadChunks o. Ä.).
    Loaderloop::setColumnSampler(&heightGen_);
    Loaderloop::setDensitySampler(&densityFn_);
    Loaderloop::setBlockVolumeSampler(&blockVolumeFn_);
    render::RegionMeshStore::setEnabled(kUseRegionRendering);
    // VOR dem ersten Pool-Upload setzen (bestimmt das Pool-VAO-Layout).
    render::RegionMeshStore::setFarPoolMDI(kUseFarPoolMDI);
    // LOD-Cross-Fade (Nahband): Fensterlänge aus game.json, an/aus per Toggle.
    render::RegionMeshStore::setLodCrossFade(kUseLodCrossFade);
    render::RegionMeshStore::setLodFadeSeconds(config_.lodFadeSeconds);
    // Alpha-Einblenden neuer Chunks (0 = aus). Gilt für BEIDE Render-Pfade —
    // der Legacy-Pfad liest denselben Wert.
    render::RegionMeshStore::setAppearFadeSeconds(config_.chunkAppearFadeSeconds);
    // Muss VOR dem ersten Chunk-Request stehen — die Worker lesen den Wert nur.
    ChunkMesher::setVolumeMaxLod(config_.blockVolumeMaxLod);
    ChunkManager::setDrawDistanceFactor(config_.renderDistanceDrawPct);
    ChunkManager::setTextureFadePct(config_.textureFadePct);
    // Startwert des Rand-Overlays; das Debug-Menü schaltet denselben Schalter.
    development::blockOverlayEnabled = config_.blockOverlayBorder;
    ChunkManager::setFarChunkBand(config_.farChunkBandChunks);
    chunkManager_.setFarMorphBand(fullVoxelRadiusChunks_, config_.farMorphBandChunks);
    render::RegionMeshStore::setUploadMsBudget(config_.gpuUploadBudgetMs);
}

void TerrainWorld::reload() {
    // Default reload: re-mesh all existing chunks. Worlds with their own scene
    // setup (e.g. flecsSystemTest) override this to fully reload the chunk scene.
    chunkManager_.rebuildAll();
}

void TerrainWorld::consumeChunkResults(std::vector<LoadResult>& results) {
    const int camCX = static_cast<int>(std::floor(camera.Position.x / CHUNK_SIZE));
    const int camCZ = static_cast<int>(std::floor(camera.Position.z / CHUNK_SIZE));
    const int fullRadius = std::min(fullVoxelRadiusChunks_, renderDistanceChunks_);
    chunkManager_.commitChunkResults(results, camCX, camCZ, fullRadius);
}

bool TerrainWorld::areStreamedChunksReady() const {
    return chunkManager_.areStreamedChunksReady();
}

// Blockierendes Start-Preload (preloadRadiusChunks aus game.json): generiert,
// mesht und lädt den Startbereich komplett, BEVOR der Update-Loop startet —
// keine Generierungs-Ruckler in den ersten Sekunden. Läuft auf dem Setup-/
// Main-Thread: der Update-Thread existiert noch nicht (chunkManager_ exklusiv),
// und der GL-Kontext ist hier current (setUpWorld macht bereits GL-Aufrufe).
// ACHTUNG: nicht vom detachten World-Switch-Thread aufrufen (kein GL-Kontext).
void TerrainWorld::waitForLoadedChunks(int radiusChunks) {
    const int fullR  = std::min(fullVoxelRadiusChunks_, renderDistanceChunks_);
    const int radius = std::min(radiusChunks, fullR);
    if (radius <= 0 || (!densityFn_ && !chunkGen_)) return;

    const int camCX = static_cast<int>(std::floor(camera.Position.x / CHUNK_SIZE));
    const int camCZ = static_cast<int>(std::floor(camera.Position.z / CHUNK_SIZE));
    Loaderloop::setChunkPriorityCenter(camCX, camCZ);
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

    // Statt einer blinden Erfolgsmeldung: den echten Zustand melden. Wenn hier
    // etwas fehlt, hat der Startbereich ein Loch — das soll man sehen.
    const ChunkManager::LoadStatus st = chunkManager_.loadStatus(camCX, camCZ, radius);
    if (st.complete())
        std::cout << "[preload] fertig - alle " << st.expected
                  << " Chunks im Umkreis r=" << radius << " geladen." << std::endl;
    else
        std::cout << "[preload] UNVOLLSTAENDIG - " << st.ready << "/" << st.expected
                  << " Chunks geladen (fehlt " << st.missing
                  << ", Worker " << st.inFlight
                  << ", dirty " << st.dirty
                  << ", LOD " << st.wrongLod
                  << ", Upload " << st.pendingUploads << ")" << std::endl;
}

ChunkManager::LoadStatus TerrainWorld::chunkLoadStatus() const {
    // Derselbe Radius, den updateTerrain streamt — alles darüber hinaus ist
    // Fernband (Heightmap-Tiles), also keine „Chunks im Umkreis“.
    const int fullR = std::min(fullVoxelRadiusChunks_, renderDistanceChunks_);
    const int camCX = static_cast<int>(std::floor(camera.Position.x / CHUNK_SIZE));
    const int camCZ = static_cast<int>(std::floor(camera.Position.z / CHUNK_SIZE));
    return chunkManager_.loadStatus(camCX, camCZ, fullR);
}

bool TerrainWorld::allChunksLoaded() const {
    return chunkLoadStatus().complete();
}

void TerrainWorld::reportChunkLoadState(int camCX, int camCZ, int radius) {
    const ChunkManager::LoadStatus st = chunkManager_.loadStatus(camCX, camCZ, radius);
    const bool done = st.complete();
    // Nur bei echter Änderung ausgeben: im Ruhezustand bleibt die Konsole still.
    if (done == loadReportDone_ && st.ready == loadReportReady_) return;
    loadReportDone_  = done;
    loadReportReady_ = st.ready;

    if (done) {
        std::cout << "[chunks] fertig geladen - alle " << st.expected
                  << " Chunks im Umkreis r=" << radius << std::endl;
    } else {
   /*     std::cout << "[chunks] laedt " << st.ready << "/" << st.expected
                  << " (fehlt " << st.missing
                  << ", Worker " << st.inFlight
                  << ", dirty " << st.dirty
                  << ", LOD " << st.wrongLod
                  << ", Upload " << st.pendingUploads
                  << ", fern " << st.farTilesInFlight << "+" << st.farRegionsInFlight
                  << ")" << std::endl;*/
    }
}

void TerrainWorld::setTerrain(TerrainColumnFn fn) {
    heightGen_ = std::move(fn);
    chunkGen_  = [this](Chunk& chunk) { fillChunkFromColumns(chunk, heightGen_); };
}

void TerrainWorld::fillChunkFromColumns(Chunk& chunk, const TerrainColumnFn& col) {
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

void TerrainWorld::setTerrain(TerrainDensityFn fn, TerrainBlockVolumeFn blockVolumeFn) {
    densityFn_ = std::move(fn);
    blockVolumeFn_ = std::move(blockVolumeFn);
    chunkGen_  = [this](Chunk& chunk) {
        fillChunkFromDensity(chunk, densityFn_, config_.densityLattice, blockVolumeFn_);
    };
}

// Dünner Wrapper über densityFillBlocks (TerrainSource.h) — der Kern ist
// Chunk-frei, damit die Loader-Worker die Generierung direkt ausführen können
// (requestChunkGenerate). Dieser Wrapper läuft nur noch im Legacy-/Paritäts-
// Pfad auf dem Update-Thread; die Umschaufel-Kosten sind dort egal.
void TerrainWorld::fillChunkFromDensity(Chunk& chunk, const TerrainDensityFn& fn, int lattice,
                                        const TerrainBlockVolumeFn& blockVolumeFn) {
    std::vector<BlockId> blocks(
        static_cast<size_t>(CHUNK_SIZE) * CHUNK_SIZE * CHUNK_HEIGHT, 0);
    densityFillBlocks(blocks, chunk.getChunkX(), chunk.getChunkZ(), fn, lattice);
    std::vector<Block_Data> blockData;
    applyDensityBlockVolumes(blocks, blockData, chunk.getChunkX(), chunk.getChunkZ(), blockVolumeFn);
    for (int y = 0; y < CHUNK_HEIGHT; ++y)
        for (int z = 0; z < CHUNK_SIZE; ++z)
            for (int x = 0; x < CHUNK_SIZE; ++x) {
                const size_t i = static_cast<size_t>(y) * CHUNK_SIZE * CHUNK_SIZE
                               + static_cast<size_t>(z) * CHUNK_SIZE + x;
                const BlockId b = blocks[i];
                if (b) {
                    chunk.setBlock(x, y, z, b);
                    if (!blockData.empty()) chunk.setBlockVolume(x, y, z, blockData[i].blockVolume);
                }
            }
}

void TerrainWorld::handleBlockEditInput() {
    // Nur bauen, wenn die Maus gefangen ist — im UI-Modus gehören Klicks der GUI.
    if (mouseFree_.load(std::memory_order_relaxed)) return;

    // Blocktyp per Zifferntaste 1..9 (IDs der BlockLib; 0 ist Luft).
    for (int blockSlot = 0; blockSlot < 9; ++blockSlot) {
        if (!inputManager.isKeyPressed(GLFW_KEY_1 + blockSlot)) continue;
        const int selectedBlockId = blockSlot + 1;
        if (selectedBlockId < blockLib_.blockCount()) {
            selectedBlock_ = static_cast<BlockId>(selectedBlockId);
            std::cout << "[build] Blocktyp " << selectedBlockId << std::endl;
        }
    }

    const bool breakButtonPressed = inputManager.isPressed(InputAction::Attack);
    const bool placeButtonPressed = inputManager.isPressed(InputAction::Interact);
    if (!breakButtonPressed && !placeButtonPressed) return;

    int hitBlockX, hitBlockY, hitBlockZ;
    int hitNormalX, hitNormalY, hitNormalZ;
    if (!chunkManager_.raycastBlock(camera.Position, camera.Front, kEditReach,
                                    hitBlockX, hitBlockY, hitBlockZ,
                                    hitNormalX, hitNormalY, hitNormalZ))
        return;

    if (breakButtonPressed) {
        chunkManager_.setBlock(hitBlockX, hitBlockY, hitBlockZ, Air);
    } else if (hitNormalX != 0 || hitNormalY != 0 || hitNormalZ != 0) {
        // Ohne Trefferfläche (Kamera steckt im Block) gäbe es keine sinnvolle
        // Platzierungsposition — dann lieber nichts tun.
        const int placementX = hitBlockX + hitNormalX;
        const int placementY = hitBlockY + hitNormalY;
        const int placementZ = hitBlockZ + hitNormalZ;

        // Untere Hälfte eines 2×2×2-Blocks. Bitweise ODER-Verknüpfung setzt
        // die vier unteren Teilwürfel; logisches || würde nur 0 oder 1 liefern.
        constexpr uint8_t lowerHalfSlabVolume =
            U_LinksVorne | U_RechtsVorne | U_LinksHinten | U_RechtsHinten;
        chunkManager_.setBlock(placementX, placementY, placementZ,
                               selectedBlock_, lowerHalfSlabVolume);
    }
}

void TerrainWorld::updateTerrain(float deltaTime) {
    // Bauen/Abbauen zuerst: die Debug-Ansicht soll Änderungen desselben Ticks
    // bereits mit anzeigen.
    handleBlockEditInput();

#ifdef GAME_DEV_TOOLS
    auto& terrainDebugBoxes = terrainColliderDebugSnapshot_.getWriteBuffer();
    if (colliderDebugSettings::showTerrain.load(std::memory_order_relaxed)) {
        chunkManager_.collectColliderDebugBoxes(
            camera.Position,
            colliderDebugSettings::terrainRadius.load(std::memory_order_relaxed),
            terrainDebugBoxes);
    } else {
        terrainDebugBoxes.clear();
    }
    terrainColliderDebugSnapshot_.publish();
#endif

    // Kamerafolgendes Streaming (Update-Thread), zweistufig (Phase 2):
    //  - Nahband [0, fullR]: volle Voxel-Chunks (Edits/greedy), wie bisher.
    //  - Fernband (fullR, renderDistance]: Heightmap-Tiles ohne Blockdaten.
    // fullR >= renderDistance ⇒ Fernband aus ⇒ exakt altes Verhalten (Paritäts-Toggle).
    int camCX = static_cast<int>(std::floor(camera.Position.x / CHUNK_SIZE));
    int camCZ = static_cast<int>(std::floor(camera.Position.z / CHUNK_SIZE));
    const int fullR = std::min(fullVoxelRadiusChunks_, renderDistanceChunks_);
    // Tick-Slicing: LOD-Wechsel, Dirty-Rebuilds und Entladen laufen getrennt,
    // der Ringscan ist ebenfalls getaktet.
    ++updateTick_;
    if (updateTick_ % 3 == 0) chunkManager_.updateChunkLods(camCX, camCZ);
    // Budget 128: rebuildAll/Nachbar-Dirty darf den Loader nicht in EINEM Tick
    // fluten (Worker-/Upload-Burst = Ruckler). Rest bleibt dirty, kommt nächsten Tick.
    if (updateTick_ % 3 == 1) chunkManager_.checkDirtyChunks(camCX, camCZ, 128);
    // Autosave der Spieler-Deltas (~alle 2,5 s bei 120 Hz). Serialisiert nur
    // Dirty-Regionen; das Schreiben übernimmt der Save-Thread (kein I/O hier).
    if (updateTick_ % 300 == 0) chunkManager_.editStore().flushDirty();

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
    Loaderloop::setChunkPriorityCenter(scx, scz);

    if (updateTick_ % 2 == 0) {
        if (densityFn_) {
            // FOV-Priorität: Blickrichtung (XZ-normalisiert) an den Ring-Scan
            // durchreichen — Chunks im Sichtfeld entstehen zuerst. Blick fast
            // senkrecht (XZ-Anteil winzig) ⇒ keine Richtung ⇒ reine Ringe.
            const float fl = std::sqrt(camera.Front.x * camera.Front.x +
                                       camera.Front.z * camera.Front.z);
            const float fwdX = fl > 0.3f ? camera.Front.x / fl : 0.f;
            const float fwdZ = fl > 0.3f ? camera.Front.z / fl : 0.f;
            // Worker-Generierung: Fill läuft auf den Loader-Threads (high-prio,
            // überholt Fern-Region-Builds) — hier nur noch Ring-Scan + Requests.
            nearStreamCreated_ = chunkManager_.streamAroundGenerate(
                scx, scz, fullR, streamBudgetPerTick_, config_.densityLattice,
                fwdX, fwdZ);
        } else if (chunkGen_)
            nearStreamCreated_ = chunkManager_.streamAround(scx, scz, fullR,
                                                            streamBudgetPerTick_, chunkGen_);
    }
    // Ladezustand melden (~2x/s bei 120 Hz). Tick 7 mod 60: liegt weder auf dem
    // Streaming-Tick (%2==0) noch auf dem LOD-Vollscan (%3==0).
    if (updateTick_ % 120 == 7) reportChunkLoadState(camCX, camCZ, fullR);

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

        // Stufe 1 vor Stufe 2: solange das Nahband noch Löcher anfordert, ruht
        // das Fernband (s. nearStreamCreated_ in TerrainWorld.h). Der
        // Verhungerungs-Schutz lässt es nach kFarStarveLimit Ticks trotzdem
        // einmal laufen, damit der Horizont im Dauerflug nicht ausdünnt.
        const bool nearBusy = nearStreamCreated_ > 0;
        if (nearBusy && farStarveTicks_ < kFarStarveLimit) {
            ++farStarveTicks_;
        } else {
            farStarveTicks_ = 0;
            const int farCreated = chunkManager_.streamFarAround(
                camCX, camCZ, fullR, renderDistanceChunks_, farStreamBudgetPerTick_);
            // Stufe 3: Fern-Regionen sind die entferntesten Tiles überhaupt —
            // erst wenn auch der Chunk-Tile-Ring nichts Neues mehr braucht.
            if (regionFar && farCreated == 0)
                chunkManager_.streamFarRegionsAround(camCX, camCZ, fullR,
                                                     renderDistanceChunks_, 24);
        }

        ++farTick_;
        if (farTick_ % 4 == 0)
            chunkManager_.updateFarTiles(camCX, camCZ, fullR, renderDistanceChunks_, 128);
        if (regionFar && farTick_ % 4 == 2) // versetzt: nie beide Sweeps im selben Tick
            chunkManager_.updateFarRegions(camCX, camCZ, fullR, renderDistanceChunks_, 32);
    }
}

void TerrainWorld::renderTerrain() {
    // Draw-Call-Statistik: Vorher/Nachher-Messung fürs Region-Batching (Phase 1).
    drawstats::beginFrame();

    // Frame-Zeit mitschreiben (Render-Thread). Ein Stutter ist ein EINZELNER
    // langer Frame — der Mittelwert zeigt ihn nicht, deshalb worst + Spike-Zähler.
    static double lastFrameTime = 0.0;
    const double nowSec = glfwGetTime();
    if (lastFrameTime > 0.0)
        drawstats::addFrameTime((nowSec - lastFrameTime) * 1000.0);
    lastFrameTime = nowSec;

    static unsigned statsFrame = 0;
    if (++statsFrame % 300 == 0) {
        const double meanMs = drawstats::frameCount > 0
            ? drawstats::frameMsSum / drawstats::frameCount : 0.0;
        const double meanDrawMs = drawstats::frameCount > 0
            ? drawstats::drawMsSum / drawstats::frameCount : 0.0;
        std::ostringstream line;
        line << "[frametime] mean=" << meanMs
             << "ms draw=" << meanDrawMs
             << "ms worstDraw=" << drawstats::worstDrawMs
             << "ms worst=" << drawstats::frameMsWorst
             << "ms spikes>2x=" << drawstats::frameSpikes2
             << " spikes>4x=" << drawstats::frameSpikes4
             << " worstUploadKB=" << (drawstats::worstUploadBytes / 1024)
             << " worstUploadMs=" << drawstats::worstUploadMs
             << " growths=" << drawstats::windowGrowths
             << " compactions=" << drawstats::windowCompactions
             << "\n";
        drawstats::resetFrameWindow();
        line << "[drawstats] drawCalls=" << drawstats::lastDrawCalls
             << " subDraws=" << drawstats::lastSubDraws
             << " (fern=" << drawstats::lastSubDrawsFar << ")"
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

    // O: Occlusion-Culling an/aus (Diagnose — verschwinden Löcher mit O, sind es
    // Verdeckungs- und keine Streaming-Fehler).
    bool oNow = glfwGetKey(window.getGLFWwindow(), GLFW_KEY_O) == GLFW_PRESS;
    if (oNow && !oPrevRaw_) {
        bool on = !occlusionEnabled_.load(std::memory_order_relaxed);
        occlusionEnabled_.store(on, std::memory_order_relaxed);
        std::cout << "[occlusion] " << (on ? "an" : "aus") << std::endl;
    }
    oPrevRaw_ = oNow;

    // L: LOD-Cross-Fade an/aus (A/B-Diagnose — poppen die LOD-Wechsel mit L wieder
    // hart, war der Fade die Ursache eines etwaigen Artefakts).
    bool lNow = glfwGetKey(window.getGLFWwindow(), GLFW_KEY_L) == GLFW_PRESS;
    if (lNow && !lPrevRaw_) {
        bool on = !render::RegionMeshStore::lodCrossFade();
        render::RegionMeshStore::setLodCrossFade(on);
        // Einblenden neuer Chunks mitschalten: so hebelt EIN Tastendruck den
        // kompletten Fade-Pfad aus (Pass A2 + Cross-Fade-Vorgänger). Damit lässt
        // sich am laufenden Bild A/B messen, ob der Fade Frame-Zeit kostet —
        // die [frametime]-Zeile in drawstats.log ist die Gegenprobe.
        render::RegionMeshStore::setAppearFadeSeconds(
            on ? config_.chunkAppearFadeSeconds : 0.f);
        std::cout << "[lod-crossfade] " << (on ? "an" : "aus")
                  << " (inkl. Chunk-Einblenden)" << std::endl;
    }
    lPrevRaw_ = lNow;

    // Z: Reverse-Z + Float-Tiefe (FBO) an/aus — der Fern-Shimmer-Fix. Default AUS
    // (exakt altes Verhalten); an = gleichmäßige Tiefen-Präzision bis zur Fernebene.
    // Nächster beginScene übernimmt die Umschaltung (1 Frame Latenz, unkritisch).
    bool zNow = glfwGetKey(window.getGLFWwindow(), GLFW_KEY_Z) == GLFW_PRESS;
    if (zNow && !zPrevRaw_) {
        bool on = !render::reverseZ();
        render::setReverseZ(on);
        std::cout << "[reverse-z] " << (on ? "an" : "aus") << std::endl;
    }
    zPrevRaw_ = zNow;

    // M: MSAA an/aus (A/B gegen geometrisches Aliasing/Moiré auf fernen Block-
    // Flächen). Default-FB ist multisampled → glEnable/glDisable(GL_MULTISAMPLE)
    // schaltet die Multisample-Rasterung live um.
    bool mNow = glfwGetKey(window.getGLFWwindow(), GLFW_KEY_M) == GLFW_PRESS;
    if (mNow && !mPrevRaw_) {
        msaaOn_ = !msaaOn_;
        if (msaaOn_) glEnable(GL_MULTISAMPLE); else glDisable(GL_MULTISAMPLE);
        std::cout << "[msaa] " << (msaaOn_ ? "an" : "aus") << std::endl;
    }
    mPrevRaw_ = mNow;

    // Upload-Budget: kameranahe Chunks zuerst. Kameraposition aus dem Snapshot-View
    // (render-thread-safe, dieselbe Quelle wie drawChunks).
    {
        const glm::mat4 view   = camera.GetViewMatrixFromSnapshot();
        const glm::vec3 camPos = glm::vec3(glm::inverse(view)[3]);
        const int camCX = static_cast<int>(std::floor(camPos.x / CHUNK_SIZE));
        const int camCZ = static_cast<int>(std::floor(camPos.z / CHUNK_SIZE));
        render::flushChunkGpuUploads(gpuUploadBudgetBytes_, camCX, camCZ);
    }

    // Queries nur im INNEREN Nahband (max. 32 Chunks): jenseits ~500 m ist die
    // Depth-Präzision (Far-Plane ~11 km) zu grob für stabile Box-Tests — Queries
    // flackerten dort beim Bewegen — und Zeichnen ist billiger als Testen.
    // -1 = Occlusion aus (O-Toggle).
    const int occlR = occlusionEnabled_.load(std::memory_order_relaxed)
                          ? std::min(fullVoxelRadiusChunks_, 32) : -1;
    // CPU-Zeit des Draw-Submits getrennt mitschreiben (s. drawstats::frameDrawMs):
    // sie sagt, ob die Frame-Zeit an der Sub-Draw-ANZAHL hängt oder an der GPU.
    const double tDraw = glfwGetTime();
    chunkManager_.drawChunks(camera, window, blockLib_, renderDistanceChunks_, occlR,
                             currentFog());
    drawstats::frameDrawMs += (glfwGetTime() - tDraw) * 1000.0;


}
