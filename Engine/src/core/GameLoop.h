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
    void stop();

private:
    void run();

    std::atomic<bool> running{false};
    std::thread loopThread;
    WorldBase* world{nullptr};
    double targetDeltaSeconds{1.0 / 60.0}; // 60 Updates pro Sekunde
};

#endif //GAME_ENVIROMENT_GAMELOOP_H