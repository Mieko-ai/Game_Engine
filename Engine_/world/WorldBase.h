//
// Created by Konstantin on 18.05.2026.
//

#ifndef GAME_ENGINE_WORLDBASE_H
#define GAME_ENGINE_WORLDBASE_H
#include "core/Camera.h"
#include "ecs/EcsDatenbank.h"
#include "Render/Window.h"
#include "Resources/InputManager.h"
#include "core/GameLoop.h"
#include "core/SnapshotBuilder.h"
#include "ecs/ecs_rendersnapshot.h"
#include "render/render_drawEntities.h"
#include "world/ChunkManager.h"
#include "world/BlockLib.h"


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

    void forceLoad();


    //update
    virtual void onUpdate(float deltaTime);

    //render
    virtual void onRender(double deltaTime);

    void updateLoader(); // Todo loaderSystem



    void manageUpdate(float deltaTime);
    void manageRender(double deltaTime);
protected:
    Window &window;
    ecs::EcsDatenbank ecs_datenbank;
    InputManager inputManager;

    std::unique_ptr<GameLoop> updateLoop; // Update-Schleife für diese Welt
    Camera camera;

    flecs::world world;
    std::vector<std::unique_ptr<ME_Plugin>> plugins;


    render::render_drawEntities renderDrawEntitiesObjekt;

    SnapshotBuilder<RenderSnapshot> renderSnapShot;

    std::vector<LoadResult> readyCpuResults_;

    ChunkManager chunkManager_;
    BlockLib     blockLib_;
    static inline int globalLodLevel_ = 0;


    void addPlugin(std::unique_ptr<ME_Plugin> plugin);
};


#endif //GAME_ENGINE_WORLDBASE_H
