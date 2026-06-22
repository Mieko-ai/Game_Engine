#include "GameLoop.h"


#include "world/WorldBase.h"

// ... existing code ...

GameLoop::GameLoop(WorldBase *world) : world(world) {
}

// ... existing code ...

GameLoop::~GameLoop() {
    stop();
}

// ... existing code ...

void GameLoop::start() {
    if (running.load()) return;
    running.store(true);
    loopThread = std::thread(&GameLoop::run, this);
}

// ... existing code ...

void GameLoop::requestStop() {
    running.store(false);
}

void GameLoop::waitForStop() {
    if (loopThread.joinable()) {
        loopThread.join();
    }
}

void GameLoop::stop() {
    requestStop();
    waitForStop();
}

// ... existing code ...

void GameLoop::run() {
    float lastTime = glfwGetTime(); // Sekunden seit Init

    while (running.load()) {

        float now = glfwGetTime();

        float deltaTime = now - lastTime;
        lastTime = now;

        // DeltaTime messen
        double ms = deltaTime * 1000.0;
    //    printf("Upatezeit: %.3f ms (%.1f FPS)\n", ms, 1.0/deltaTime);

        if (world) {
            world->manageUpdate(deltaTime);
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
