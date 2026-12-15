#include "GreenFloraRuntime.h"

#include "GreenFloraTerrain.h"
#include "loading/Loaderloop.h"

#include <iostream>

GreenFloraRuntime::GreenFloraRuntime(Window& window) : TerrainWorld(window) {}

void GreenFloraRuntime::updateTerrain(float deltaTime) {
    TerrainWorld::updateTerrain(deltaTime);
    chunkObjects_.update(camera.Position, chunkManager_, world);
}

void GreenFloraRuntime::reload() {
    // Erst asynchrone Objekt-Loads beenden, dann Entities entfernen. So können
    // alte Ladeergebnisse beim Regenerieren keine Objekte wiederherstellen.
    Loaderloop::waitUntilDone();
    updateLoader();
    chunkObjects_.unloadAll();

    greenFlora::reloadNoiseLayers();
    chunkManager_.clearAll();
    std::cout << "[GreenFlora] Weltkonfiguration neu geladen; Chunks regenerieren\n";
}
