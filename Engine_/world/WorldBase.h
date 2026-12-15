//
// Created by Konstantin on 18.05.2026.
//

#ifndef GAME_ENGINE_WORLDBASE_H
#define GAME_ENGINE_WORLDBASE_H
#include "../render/Window.h"
#include "../resources/InputManager.h"
#include "../core/GameLoop.h"
#include "core/SnapshotBuilder.h"
#include "render/ColliderDebug.h"
#include "ecs/ecs_rendersnapshot.h"
#include "render/render_drawEntities.h"
#include "render/Skybox.h"
#include "render/FogParams.h"
#include "loading/LoadTypes.h"
#include <atomic>
#include <memory>

class ChunkManager; // Terrain-agnostisch: nur ein Zeiger für die Block-Kollision


// Kern-Weltklasse: Fenster, ECS, Input, Kamera, Update-Loop, Plugins und
// Entity-Loading — BEWUSST frei von Chunk-/Terrain-Code. Welten mit Terrain
// erben von TerrainWorld (Engine_/world/TerrainWorld.h), die sich über die
// virtuellen Terrain-Hooks unten einhängt.
class WorldBase {
public:
    WorldBase(Window &window);

    void setWorldChangeCallback(std::function<void(WorldBase *base)> cb) {
    //    onWorldChange = std::move(cb);
    }

    void requestStop(); // Update-Thread stoppen signalisieren
    void waitForStop(); // warten bis Update-Thread fertig ist
    void stop();        // beides zusammen

    virtual ~WorldBase();

    virtual void setUpWorld();

    void startUpdateLoop();

    // Blockierend: wartet auf den Loader und committet fertige Ergebnisse
    // (Entities hier, Chunks über den consumeChunkResults-Hook). Wird auch
    // extern gerufen (z. B. GrapplingHook) — bleibt public auf WorldBase.
    void forceLoad();

    //update
    virtual void onUpdate(float deltaTime);

    //render
    virtual void onRender(double deltaTime);

    // R-key reload. Default: nichts (kein Terrain in der Kernklasse) —
    // TerrainWorld/abgeleitete Welten überschreiben.
    virtual void reload();

    void updateLoader(); // Todo loaderSystem

    void manageUpdate(float deltaTime);
    void manageRender(double deltaTime);

protected:
    // ── Terrain-Hooks (Default: kein Terrain) ────────────────────────────────
    // TerrainWorld hängt sich hier ein; die Aufruf-Positionen in manageUpdate/
    // manageRender/updateLoader/forceLoad entsprechen exakt dem früheren
    // Inline-Code (Reihenfolge ist verhaltensrelevant — nicht verschieben).

    // Nach take_ready_cpu, VOR der Entity-Schleife: Chunk-Ergebnisse committen.
    virtual void consumeChunkResults(std::vector<LoadResult>& results) {}

    // Am Ende von manageUpdate (nach updateLoader): Streaming/LOD/Unload.
    virtual void updateTerrain(float deltaTime) {}

    // Am Ende von manageRender (nach Skybox + Entities): Chunk-Draw + Diagnose.
    virtual void renderTerrain() {}

    // Fog fürs Entity-Rendering (und Terrain). Default: praktisch kein Nebel —
    // TerrainWorld leitet Start/Ende aus der Renderdistanz ab.
    virtual render::FogParams currentFog() const {
        render::FogParams fog;
        fog.start = 1e8f;
        fog.end   = 2e8f;
        return fog;
    }

    Window &window;
    InputManager inputManager;

    std::unique_ptr<GameLoop> updateLoop; // Update-Schleife für diese Welt
    Camera camera;


    flecs::world world;
    std::vector<std::unique_ptr<ME_Plugin>> plugins;

    render::render_drawEntities renderDrawEntitiesObjekt;

    SnapshotBuilder<RenderSnapshot> renderSnapShot;
    SnapshotBuilder<std::vector<ColliderDebugBox>> colliderDebugSnapshot_;
    SnapshotBuilder<std::vector<ColliderDebugBox>> terrainColliderDebugSnapshot_;

    std::vector<LoadResult> readyCpuResults_;

    Skybox skybox_;

    std::atomic<bool> mouseFree_{false}; // X toggles cursor capture / camera control
    bool xPrevRaw_ = false;              // X edge detection (render thread only)

    // Optionaler ChunkManager für die Terrain-(Block-)Kollision. TerrainWorld setzt
    // das VOR WorldBase::setUpWorld auf seinen chunkManager_; nullptr = keine
    // Block-Kollision (reine WorldBase ohne Terrain).
    ChunkManager* collisionChunks_ = nullptr;

    void addPlugin(std::unique_ptr<ME_Plugin> plugin);
};


#endif //GAME_ENGINE_WORLDBASE_H
