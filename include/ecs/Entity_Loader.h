
#pragma once
#include <cstdint>
#include <vector>

#include "../core/ThreadSafeQueue.h"
#include "Resource Manager/CreateEntity.h"
#include "ecs/Components.h"
#include "../Resource Manager/EntityManager.h"
// ---------------------------------------------
// Simple Datentypen
// ---------------------------------------------
using namespace ecs;
struct LoadRequest {
    Entity entityId;
    std::string path;
    glm::vec3 position;
};

struct LoadResult {
    Entity entityId;
    // Daten, die UPDATE braucht (CPU)
    StylesheetResourses loadedResources;
    glm::vec3 position;

    Collider loadedCollider;
    Rigidbody loadedRigidbody;

    // Daten für RENDER (CPU -> später GPU)
    std::vector<float> vertexFloats;
    std::vector<uint32_t> indices;

    bool ok = true;
    std::string errorMsg;
};

struct GpuLoadRequest{
    Entity entityId;
    std::string mesh_path;
    TextureHandle texture_handle;
    AnimationSet animation_set;
};

// ---------------------------------------------
// Asynchroner Loader (separater Thread)
// ---------------------------------------------
class Entity_Loader {
public:
    Entity_Loader() : cancel_(false), worker_([this]{ worker_loop(); }) {}
    ~Entity_Loader() {
        cancel_ = true;
        // wake up: push ein Dummy oder notify per leerem push ist hier nicht nötig,
        // weil wait_and_pop die cancel_-Flag abfragt.
        if (worker_.joinable()) worker_.join();
    }

    void enqueue_request(const LoadRequest& req) { requestQueue_.push(req); }
    std::vector<LoadResult> take_ready_cpu() { return readyCpuQueue_.drain(); }
    void stop() { cancel_ = true; }

    //für gpu loaden //Todo eigene methoden erstellen
    ThreadSafeQueue<GpuLoadRequest> requestGpuQueue_;

private:
    void worker_loop() {
        while (!cancel_) {
            LoadRequest req{};
            if (!requestQueue_.wait_and_pop(req, cancel_)) break;
            if (cancel_) break;


            LoadResult result;
            StylesheetResourses resourses;
            result.loadedResources = CreateEntity::createEntityFromStyle(req.path);
    /*        try {
                result.loadedResources = CreateEntity::createEntityFromStyle(req.path);
            } catch (const std::exception &e) {
                std::cerr <<'\n' << "(1) XD Fehler beim Erstellen der Entity: " << e.what() << '\n' << "Path: " << req.path << '\n';
                continue;
            }
            */
            ShapeKey box;
            box.type = ShapeKey::Type::Box;
            box.params = glm::vec3(0.5f); // halfExtents

            result.loadedCollider = Collider{box, glm::vec3(0)};
            result.loadedRigidbody = Rigidbody::Dynamic();

            result.position = req.position;
            result.entityId = req.entityId;
            //Todo hier später meshdaten textures ect erstellen damit render so wenig wie möglich machen muss

            readyCpuQueue_.push(std::move(result));
        }
    }

    std::atomic_bool cancel_;
    std::thread worker_;
    EntityManager* entityManager_;
    ThreadSafeQueue<LoadRequest> requestQueue_;
    ThreadSafeQueue<LoadResult> readyCpuQueue_;
};