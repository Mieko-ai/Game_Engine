#pragma once
#include <chrono>

class SimpleTimer {
public:
    void start(float durationSeconds) {
        duration  = durationSeconds;
        startTime = std::chrono::steady_clock::now();
        running   = true;
    }

    void stop() {
        running = false;
    }

    bool isRunning() const {
        if (!running) return false;
        return elapsed() < duration;
    }

    bool isFinished() const {
        if (!running) return false;
        return elapsed() >= duration;
    }

private:
    float elapsed() const {
        auto now = std::chrono::steady_clock::now();
        return std::chrono::duration<float>(now - startTime).count();
    }

    std::chrono::steady_clock::time_point startTime;
    float duration = 0.0f;
    bool  running  = false;
};
