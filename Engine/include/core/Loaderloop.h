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
            LoadRequest requestFromQueue{};
            if (!requestQueue_.wait_and_pop(requestFromQueue, cancel_)) {
                break;
            }


            //Todo MeshVertices berechnen + Mehrere oder nur ein entitie laden --> trennen
            // Szene oder optionsheet_resources
            EntityLoader entity_loader;
            if (requestFromQueue.optionSheet_File != "empty") {
                LoadResult computedResult = entity_loader.prepareComponents(requestFromQueue);
                readyCpuQueue_.push(std::move(computedResult));
            }
            // In Loaderloop::worker_loop()
            if (requestFromQueue.szene_File != "empty") {
                ResourceLoader loader;
                SceneResources scene = loader.loadSzenen(requestFromQueue.szene_File);

                for (const auto& entityDesc : scene.entities) {
                    LoadRequest entityReq;
                    entityReq.optionSheet_File = entityDesc.optionFile;
                    entityReq.entityId = requestFromQueue.entityId;

                    LoadResult result = entity_loader.prepareComponents(entityReq);
                    // ... speichere Transform wenn nötig ...
                    readyCpuQueue_.push(std::move(result));
                }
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
