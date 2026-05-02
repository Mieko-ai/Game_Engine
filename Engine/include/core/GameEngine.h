//
// Created by Konstantin on 24.12.2025.
//

#ifndef GAME_ENGINE_GAMEENGINE_H
#define GAME_ENGINE_GAMEENGINE_H

#include <mutex>
#include <Render/Window.h>
#include <Ecs/EcsDatenbank.h>
#include <world/WorldBase.h>

inline int mainSlot = -1;

class GameEngine {
public:
    GameEngine(std::string windowName);
    ~GameEngine();

    void configureWorld(WorldBase* world_base);

    void renderLoop();

    void stop();
    void stopWorld();


    void handleWorldChange(WorldBase* world_base); // Wird von Update Aufgerufen
    /*
     *1. Render unterbrechen
     *2. LadeScreen Anzeigen
     * 3. WeltLaden
     * 4. Neue Renderschleife
     */


    Window &getWindow() {
        return window;
    };

private:
    Window window;
    EcsDatenbank *ecs_datenbank = nullptr;
    WorldBase *currentWorld = nullptr;
    std::mutex worldMutex;


    void loop();
};


#endif //GAME_ENGINE_GAMEENGINE_H
