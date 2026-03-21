#pragma once
#include <vector>
#include <atomic>
#include <thread>

#include "ThreadSafeQueue.h"
#include "../../src/Resources/CreateEntity.h"
#include "Ecs/EntityLoader.h"
#include "Resources/EntityRessourceLoader/ResourceData.h"
#include "Resources/EntityRessourceLoader/ResourceLoader.h"

using namespace ecs;

class Loaderloop {
public:
    static void init(std::size_t maxRequestsInFlight = 64) {
        maxRequestsInFlight_ = maxRequestsInFlight;
        pendingRequestCount_.store(0);
        cancel_.store(false, std::memory_order_release);
        //todo threadpool durch worker = array
        worker_ = std::thread([] { worker_loop(); });
    }

    static void shutdown() {
        cancel_.store(true, std::memory_order_release);
        requestQueue_.notify_all();
        readyCpuQueue_.notify_all();
        if (worker_.joinable()) worker_.join();
    }

    static bool enqueue_request(const LoadRequest &newRequest) {
        if (!can_accept_request()) return false;
        pendingRequestCount_.fetch_add(1, std::memory_order_relaxed);
        requestQueue_.push(newRequest);
        return true;
    }

    static bool can_accept_request() {
        return pendingRequestCount_.load(std::memory_order_relaxed) < maxRequestsInFlight_;
    }

    static void take_ready_cpu(std::vector<LoadResult> &out) {
        readyCpuQueue_.drain_into(out);
    }

    static void waitUntilDone() {
        while (pendingRequestCount_.load(std::memory_order_acquire) > 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }

    static void stop() {
        cancel_.store(true, std::memory_order_release);
    }

private:
    static void worker_loop() {
        while (!cancel_.load(std::memory_order_acquire)) {
            LoadRequest req{};
            if (!requestQueue_.wait_and_pop(req, cancel_)) break;

            EntityLoader entity_loader;

            if (req.szene_File != "empty") {
                // ── Scene-Pfad ──────────────────────────────────────────
                ResourceLoader loader;
                SceneResources scene = loader.loadSzenen(req.szene_File);

                for (const auto& entityDesc : scene.entities) {
                    LoadRequest entityReq;   // ← frischer Request, keine alten Werte
                    entityReq.optionSheet_File = entityDesc.optionFile;
                    entityReq.pos               = entityDesc.position;
//                    entityReq.rotation         = entityDesc.rotation;
//                    entityReq.scale            = entityDesc.scale;
                    // entityId muss hier neu vergeben werden!
                    entityReq.entityId = -1;

                    LoadResult result = entity_loader.prepareComponents(entityReq);
                    readyCpuQueue_.push(std::move(result));
                }
            }
            else if (req.optionSheet_File != "empty") {
                // ── Einzel-Entity-Pfad ───────────────────────────────────
                LoadResult result = entity_loader.prepareComponents(req);
                readyCpuQueue_.push(std::move(result));
            }

            pendingRequestCount_.fetch_sub(1, std::memory_order_relaxed);
        }
    }
    static inline std::atomic_bool cancel_ = false;
    static inline std::size_t maxRequestsInFlight_ = 64;
    static inline std::atomic<std::size_t> pendingRequestCount_ = 0;
    static inline std::thread worker_;
    static inline ThreadSafeQueue<LoadRequest> requestQueue_;
    static inline ThreadSafeQueue<LoadResult> readyCpuQueue_;
};
