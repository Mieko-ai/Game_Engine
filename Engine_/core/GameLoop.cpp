#include "GameLoop.h"

#include <chrono>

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
    using Clock = std::chrono::steady_clock;

    // Takt als ABSOLUTER Zeitplan. Das alte sleep_for(ziel - arbeit) hat zwei
    // Fehler gemacht, die beide als Ruckeln sichtbar waren:
    //  1. Drift: der Ueberschlaf jedes Ticks summiert sich auf, weil der
    //     naechste Schlaf wieder relativ zum (schon verspaeteten) Jetzt rechnet.
    //  2. Jitter: ohne timeBeginPeriod liegt die Windows-Timerauflösung bei
    //     1-15 ms. Ein 8,33-ms-Schlaf wird dadurch unregelmaessig ueberschlafen.
    // sleep_until gegen einen festen Plan behebt (1); das kurze aktive Warten am
    // Ende behebt (2), ohne winmm/timeBeginPeriod als Abhaengigkeit zu holen.
    const auto frameTime = std::chrono::duration_cast<Clock::duration>(
        std::chrono::duration<double>(targetDeltaSeconds));
    constexpr auto spinMargin = std::chrono::microseconds(1000);

    auto nextFrame = Clock::now() + frameTime;
    double lastTime = glfwGetTime(); // Sekunden seit Init, bewusst double

    while (running.load()) {
        // glfwGetTime() waechst monoton. In float gerechnet ist die Differenz
        // zweier grosser, fast gleicher Werte auf das ULP von now quantisiert —
        // die Stufenbreite waechst mit der Laufzeit, das Ruckeln wurde nach
        // Minuten Spielzeit schlimmer. Deshalb durchgehend double.
        const double now = glfwGetTime();
        double deltaTime = now - lastTime;
        lastTime = now;

        // Ein Haenger (Breakpoint, Nachladen, Fenster verschoben) darf keinen
        // Riesenschritt integrieren, sonst tunneln Entities durchs Terrain.
        if (deltaTime > 0.25) deltaTime = 0.25;
        if (deltaTime < 0.0) deltaTime = 0.0;

        if (world) {
            world->manageUpdate(static_cast<float>(deltaTime));
        }

        // --- Frame Limiter ---
        if (nextFrame - spinMargin > Clock::now())
            std::this_thread::sleep_until(nextFrame - spinMargin);
        while (Clock::now() < nextFrame)
            std::this_thread::yield();

        nextFrame += frameTime;
        // Nach einem zu langsamen Frame den Zeitplan neu setzen statt aufzuholen;
        // sonst folgt eine Kette von Null-Schlaf-Ticks mit winzigem dt.
        const auto afterWait = Clock::now();
        if (afterWait > nextFrame + frameTime)
            nextFrame = afterWait + frameTime;
    }
}
