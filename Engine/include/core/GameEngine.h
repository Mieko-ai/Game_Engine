//
// Created by Konstantin on 24.12.2025.
//

#ifndef GAME_ENGINE_GAMEENGINE_H
#define GAME_ENGINE_GAMEENGINE_H

#include <Render/Window.h>
#include <Ecs/EcsDatenbank.h>
#include <world/WorldBase.h>


class GameEngine {
public:
    GameEngine(std::string windowName);

    void configureWorld(WorldBase* world_base);

    void renderLoop();

    void stop();


    void handleWorldChange(); // Wird von Update Aufgerufen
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
    WorldBase *currentWorld;
    std::unique_ptr<WorldBase> nextWorld;

    void loop();
};


#endif //GAME_ENGINE_GAMEENGINE_H
