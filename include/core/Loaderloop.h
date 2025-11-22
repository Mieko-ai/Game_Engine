#pragma once
#include <cstdint>
#include <vector>
#include <atomic>
#include <thread>
#include <string>
#include <glm/vec3.hpp> // nur zur Sicherheit

#include "ThreadSafeQueue.h"
#include "Resource Manager/CreateEntity.h"
#include "ecs/Components.h"
#include "../ecs/EntityManager.h"
#include "ecs/Entity_Loader.h"

// ---------------------------------------------
// Simple Datentypen
// ---------------------------------------------
using namespace ecs;



// ---------------------------------------------
// Asynchroner Loader (separater Thread) MIT LIMIT
// ---------------------------------------------
class Loaderloop {
public:
    // maxRequestsInFlight = wie viele Entities dürfen gleichzeitig "ausstehend" sein
    explicit Loaderloop(std::size_t maxRequestsInFlight = 64)
        : cancel_(false),
          maxRequestsInFlight_(maxRequestsInFlight),
          pendingRequestCount_(0),
          worker_([this]{ worker_loop(); })
    {}

    ~Loaderloop() {
        cancel_.store(true, std::memory_order_release);
        requestQueue_.notify_all();
        readyCpuQueue_.notify_all();
        requestGpuQueue_.notify_all();
        // ThreadSafeQueue::wait_and_pop() muss cancel_ respektieren -> bricht raus
        if (worker_.joinable()) worker_.join();
    }

    // Versuch, neuen LoadRequest reinzustellen.
    // return true = angenommen
    // return false = abgelehnt, weil wir am Limit sind
    bool enqueue_request(const LoadRequest& newRequest) {
        // erst prüfen ob wir unter Limit sind
        if (!can_accept_request()) {
            // zu viele gleichzeitig -> Caller muss später nochmal probieren
            return false;
        }

        // wir reservieren einen Slot
        pendingRequestCount_.fetch_add(1, std::memory_order_relaxed);

        // jetzt wirklich in Queue legen
        requestQueue_.push(newRequest);
        return true;
    }

    bool can_accept_request() const {
        return pendingRequestCount_.load(std::memory_order_relaxed) < maxRequestsInFlight_;
    }

    // CPU-Ergebnisse vom Loader einsammeln (im Update-Thread aufrufen)
    void take_ready_cpu(std::vector<LoadResult>& out) {
        readyCpuQueue_.drain_into(out);
    }

    void stop() { cancel_ = true; }

    // Für GPU Requests (noch unlimitiert, kannst du gleiches Prinzip kopieren)
    ThreadSafeQueue<GpuLoadRequest> requestGpuQueue_;
    ThreadSafeQueue<GpuWorldUpdate> readyGpuApplyQueue_;

private:
    void worker_loop() {
        while (!cancel_) {
            LoadRequest requestFromQueue{};
            if (!requestQueue_.wait_and_pop(requestFromQueue, cancel_)) {
                // Abbruch oder nichts zu tun
                break;
            }

            // WICHTIG:
            // Wir haben einen Slot reserviert als wir enqueue_request() gemacht haben.
            // Der Slot soll wieder frei werden, sobald wir die Arbeit für diesen Request
            // abgeschlossen UND in readyCpuQueue_ gelegt haben.
            // Heißt: wir geben erst am Ende wieder frei.

            Entity_Loader load_entity;
            LoadResult computedResult = load_entity.loadCpuEntity(requestFromQueue);
            readyCpuQueue_.push(std::move(computedResult));

            // Slot wieder freigeben -> ein neuer Request darf rein
            pendingRequestCount_.fetch_sub(1, std::memory_order_relaxed);
        }
    }

    std::atomic_bool cancel_;

    // Limit-Config
    const std::size_t maxRequestsInFlight_;

    // wie viele Requests sind gerade "unterwegs"
    // = im requestQueue_ oder gerade im worker in Bearbeitung
    std::atomic<std::size_t> pendingRequestCount_;

    std::thread worker_;

    EntityManager* entityManager_ = nullptr;

    ThreadSafeQueue<LoadRequest> requestQueue_;
    ThreadSafeQueue<LoadResult>  readyCpuQueue_;
};
