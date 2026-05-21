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


struct renderSnapshotPackage {
    
};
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
protected:
    Window &window;
    ecs::EcsDatenbank ecs_datenbank;
    InputManager inputManager;

    std::unique_ptr<GameLoop> updateLoop; // Update-Schleife für diese Welt
    Camera camera;




private:
    void manageUpdate(float deltaTime);
    void manageRender(double deltaTime);
};


#endif //GAME_ENGINE_WORLDBASE_H
