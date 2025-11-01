#include "core/Gameloop.h"

#include <GLFW/glfw3.h>
#include <iostream>
#include <ostream>

#include "world/WorldBase.h"

// ... existing code ...

Gameloop::Gameloop(WorldBase *world) : world(world) {
}

// ... existing code ...

Gameloop::~Gameloop() {
    stop();
}

// ... existing code ...

void Gameloop::start() {
    if (running.load()) return;
    running.store(true);
    loopThread = std::thread(&Gameloop::run, this);
}

// ... existing code ...

void Gameloop::stop() {
    if (!running.load()) return;
    running.store(false);
    if (loopThread.joinable()) {
        loopThread.join();
    }
}

// ... existing code ...

void Gameloop::run() {
    float lastTime = glfwGetTime(); // Sekunden seit Init

    while (running.load()) {
        float now = glfwGetTime();

        float deltaTime = now - lastTime;
        lastTime = now;

        // DeltaTime messen
        double ms = deltaTime * 1000.0;
    //    printf("Upatezeit: %.3f ms (%.1f FPS)\n", ms, 1.0/deltaTime);

        if (world) {
            world->update(deltaTime);
        }
        // --- Frame Limiter ---
        double workTime = glfwGetTime() - now;
        if (workTime < targetDeltaSeconds) {
            double sleepTime = targetDeltaSeconds - workTime;
            // Vorsicht: sleep_for nimmt Sekunden -> chrono::duration
            std::this_thread::sleep_for(std::chrono::duration<double>(sleepTime));
        }
    }
}
