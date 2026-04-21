//
// Created by Konstantin on 14.09.2025.
//

#ifndef GAME_ENVIROMENT_GAMELOOP_H
#define GAME_ENVIROMENT_GAMELOOP_H

#include <atomic>
#include <thread>

// Vorwärtsdeklaration, um Include-Zyklen zu vermeiden
class WorldBase;

class GameLoop {
public:
    explicit GameLoop(WorldBase* world);
    ~GameLoop();

    void start();
    void requestStop(); // nur Signal setzen
    void waitForStop(); // nur warten bis Thread fertig
    void stop();        // requestStop + waitForStop

private:
    void run();

    std::atomic<bool> running{false};
    std::thread loopThread;
    WorldBase* world{nullptr};
    double targetDeltaSeconds{1.0 / 120.0}; // 120 Updates pro Sekunde
};

#endif //GAME_ENVIROMENT_GAMELOOP_H