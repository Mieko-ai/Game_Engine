//
// Created by Konstantin on 18.10.2025.
//

#ifndef GAME_ENVIROMENT_THREADSAFEQUEUE_H
#define GAME_ENVIROMENT_THREADSAFEQUEUE_H
#include <condition_variable>
#include <deque>
#include <iterator>
#include <mutex>
#include <atomic>
#include <vector>

// ---------------------------------------------
// Einfache thread-sichere Queue (für Requests/Results)
// ---------------------------------------------
template <typename T>
class ThreadSafeQueue {
public:
    void push(T value) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            queue_.push_back(std::move(value));
        }
        cv_.notify_one();
    }

    // blockierender Pop (für Worker)
    bool wait_and_pop(T& out, const std::atomic_bool& cancelFlag) {
        std::unique_lock<std::mutex> lock(mutex_);
        cv_.wait(lock, [&]{
            return cancelFlag.load(std::memory_order_acquire) || !queue_.empty();
        });

        // Bevorzugt Items entnehmen, auch wenn Abbruch angefordert wurde
        if (!queue_.empty()) {
            out = std::move(queue_.front());
            queue_.pop_front();
            return true;
        }

        // Keine Items, aber Abbruch -> beenden
        if (cancelFlag.load(std::memory_order_relaxed))
            return false;

        // Fallback (sollte durch das Prädikat praktisch nicht auftreten)
        return false;
    }

    // Möglichkeit, wartende Threads beim Setzen von cancel_ zu wecken
    void notify_all() {
        cv_.notify_all();
    }


    void drain_into(std::vector<T>& out) {
        std::lock_guard<std::mutex> lock(mutex_);
        out.clear();
        while (!queue_.empty()) {
            out.push_back(std::move(queue_.front()));
            queue_.pop_front();
        }
    }

    // non-blocking Drain (für Frame-Enden)
    std::vector<T> drain() {
        std::vector<T> items;
        drain_into(items);
        return items;
    }

    bool try_pop(T& out) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (queue_.empty()) return false;
        out = std::move(queue_.front());
        queue_.pop_front();
        return true;
    }

    // Entfernt das aktuell beste Element. Der Vergleich läuft unter demselben
    // Lock wie das Entfernen, damit mehrere Worker die Queue sicher teilen.
    template <typename Compare>
    bool try_pop_best(T& out, Compare compare) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (queue_.empty()) return false;
        auto best = queue_.begin();
        for (auto it = std::next(best); it != queue_.end(); ++it)
            if (compare(*it, *best)) best = it;
        out = std::move(*best);
        queue_.erase(best);
        return true;
    }

    bool empty() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return queue_.empty();
    }

private:
    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::deque<T> queue_;
};

#endif // GAME_ENVIROMENT_THREADSAFEQUEUE_H
