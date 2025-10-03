//
// Created by Konstantin on 14.09.2025.
//

#ifndef GAME_ENVIROMENT_GAMELOOP_H
#define GAME_ENVIROMENT_GAMELOOP_H

#include <atomic>
#include <thread>
#include <chrono>

// Vorwärtsdeklaration, um Include-Zyklen zu vermeiden
class WorldBase;

class Gameloop {
public:
    explicit Gameloop(WorldBase* world);
    ~Gameloop();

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