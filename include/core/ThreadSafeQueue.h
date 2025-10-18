//
// Created by Konstantin on 18.10.2025.
//

#ifndef GAME_ENVIROMENT_THREADSAFEQUEUE_H
#define GAME_ENVIROMENT_THREADSAFEQUEUE_H
#include <condition_variable>
#include <mutex>
#include <queue>
// ---------------------------------------------
// Einfache thread-sichere Queue (für Requests/Results)
// ---------------------------------------------
template <typename T>
class ThreadSafeQueue {
public:
    void push(T value) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            queue_.push(std::move(value));
        }
        cv_.notify_one();
    }

    // blockierender Pop (für Worker)
    bool wait_and_pop(T& out, std::atomic_bool& cancelFlag) {
        std::unique_lock<std::mutex> lock(mutex_);
        cv_.wait(lock, [&]{ return cancelFlag || !queue_.empty(); });
        if (cancelFlag) return false;
        out = std::move(queue_.front());
        queue_.pop();
        return true;
    }

    // non-blocking Drain (für Frame-Enden)
    std::vector<T> drain() {
        std::vector<T> items;
        std::lock_guard<std::mutex> lock(mutex_);
        while (!queue_.empty()) {
            items.push_back(std::move(queue_.front()));
            queue_.pop();
        }
        return items;
    }

    bool empty() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return queue_.empty();
    }

private:
    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::queue<T> queue_;
};
#endif //GAME_ENVIROMENT_THREADSAFEQUEUE_H