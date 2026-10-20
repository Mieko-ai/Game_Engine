#include <chrono>
#include <thread>

class FrameLimiter {
    using Clock = std::chrono::steady_clock;

public:
    explicit FrameLimiter(double fps)
        : frameTime_(std::chrono::duration_cast<Clock::duration>(
              std::chrono::duration<double>(1.0 / fps))),
          nextFrame_(Clock::now()) {}

    void wait() {
        nextFrame_ += frameTime_;
        std::this_thread::sleep_until(nextFrame_);

        // Bei einem zu langsamen Frame den Zeitplan neu starten.
        const auto now = Clock::now();
        if (now > nextFrame_ + frameTime_)
            nextFrame_ = now;
    }

private:
    Clock::duration frameTime_;
    Clock::time_point nextFrame_;
};