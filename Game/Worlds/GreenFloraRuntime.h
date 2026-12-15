#pragma once

#include "GreenFloraChunkObjects.h"
#include "world/TerrainWorld.h"

// Verbindet die allgemeinen Terrain-Hooks mit den GreenFlora-spezifischen
// Laufzeitdiensten. Die spielbare Welt selbst bleibt dadurch schlank.
class GreenFloraRuntime : public TerrainWorld {
public:
    explicit GreenFloraRuntime(Window& window);

protected:
    void updateTerrain(float deltaTime) override;
    void reload() override;

private:
    GreenFloraChunkObjects chunkObjects_;
};
