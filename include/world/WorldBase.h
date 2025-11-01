#pragma once
#include <string>
#include <vector>
#include <memory>
#include <map>
#include <utility>

#include "core/Gameloop.h"
#include "core/Shader.h"
#include "../ecs/Entity_Loader.h"
#include "core/Window.h"
#include "../core/Camera.h"
#include "ecs/World_Entities.h"
#include "../Resource Manager/EntityManager.h"


using namespace ecs;
class BoxenBase;
class Chunk;

class WorldBase {
public:
    WorldBase(World_Entities &world, Entity_Loader &loader, Window *window);

    void stop();

    virtual ~WorldBase();

    // Muss von abgeleiteten Welten implementiert werden
    virtual void loadWorld() = 0;


    void physik(float delta_time, Entity entity);

    // Update wird jede Tick vom UpdateLoop aufgerufen
    virtual void update(float deltaTime);

    // GameObject-Verwaltung
    void addObject(std::shared_ptr<BoxenBase> obj);

    const std::vector<std::shared_ptr<BoxenBase> > &getObjects() const;

    // Chunk-Handling (optional, aber als Standard vorhanden)
    virtual Chunk *getChunk(int cx, int cz);

    virtual void loadChunk(int cx, int cz);

    virtual void renderChunks();

    bool buildInstanceForEntity(ecs::Entity entity, Instance3D &outInstance, const World_Entities &world);

    void drawBatch(const Mesh &meshRef, const std::vector<Instance3D> &instanceBuffer);

    void updateAllAnimations(double deltaTime);

    void getllAnimationLayer();

    // void updateAnimation(AnimationComponent &anim, float deltaTime);

    virtual void renderAllEntities(double deltaTime); // oder ohne virtual
    void addExampleSprites();

    glm::vec2 getEntityScreenPosition(Entity);

    void uploadInstances(unsigned int vboInstances, const Instance3D *instanceData, size_t instanceCount);

protected:
    std::map<std::pair<int, int>, Chunk *> chunks;

    World_Entities &world;
    Entity_Loader &loader;

    Shader shader;
    Camera camera;
    std::unique_ptr<Gameloop> updateLoop; // Update-Schleife für diese Welt

    Window *window = nullptr; // neu

    ThreadSafeQueue<ecs::Animation_to_GPU> animationLayer_to_GPU_Entity;
    std::vector<ecs::Animation_to_GPU> animationUpdates_;
    std::vector<LoadResult> readyCpuResults_;
};
