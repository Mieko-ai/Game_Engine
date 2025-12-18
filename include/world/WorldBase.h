#pragma once
#include <string>
#include <vector>
#include <memory>
#include <map>
#include <utility>
#include <atomic>

#include "core/Gameloop.h"
#include "core/Shader.h"
#include "../core/Loaderloop.h"
#include "core/Window.h"
#include "../core/Camera.h"
#include "ecs/Ecs_Datenbank.h"
#include "../ecs/EntityManager.h"
#include "Resource Manager/InputManager.h"
#include "Resource Manager/ShaderLibary.h"


using namespace ecs;
class Chunk;

struct RenderInstance {
    glm::mat4 modelMatrix;
    glm::vec4 tintColor;
    int       animationFrameIndex;
};


struct InstanceBucket {
    std::vector<Instance3D> instances;
};

using TextureBuckets  = std::unordered_map<int, InstanceBucket>;
using MeshBuckets     = std::unordered_map<MeshID, TextureBuckets>;
using ShaderBuckets   = std::unordered_map<ShaderType, MeshBuckets>;

struct RenderSnapshot {
    ShaderBuckets shaderBuckets;
    double      deltaTime = 0;
};


struct RenderSync {
    RenderSnapshot snapshots[2];
    std::atomic<int> currentReadIndex {0};  // welche der Renderer benutzt
    std::atomic<int> renderInUseIndex {-1};  // welcher Snapshot wird gerade gerendert
};



class WorldBase {
public:
    WorldBase(Ecs_Datenbank &world, Loaderloop &loader, Window *window);

    void stop();

    virtual ~WorldBase();

    // Muss von abgeleiteten Welten implementiert werden

    //Update
    //Ecs
     void loadWorld();


    void startUpdateLoop();
    void physik(float delta_time, Entity entity);
    virtual void update(float deltaTime);
    bool buildInstanceForEntity(ecs::Entity entity, Instance3D &outInstance, const Ecs_Datenbank &world);

    void updateAllAnimationsAndApply(double deltaTime);




    //World
    virtual Chunk *getChunk(int cx, int cz);
    virtual void loadChunk(int cx, int cz);
    virtual void renderChunks();



    //Render
    void drawBatch(const Mesh &meshRef, const std::vector<Instance3D> &instanceBuffer);
    virtual void renderAllEntities(double deltaTime); // oder ohne virtual
    void renderFrame(RenderSync &renderSync);

    void renderFrameBigger(RenderSync &renderSync);

    void drawInstanced(const std::vector<Instance3D> &instanceBuffer, const Mesh *meshRef);

    void bindMesh(MeshID mesh_id);

    void addExampleSprites();
    void uploadInstances(unsigned int vboInstances, const Instance3D *instanceData, size_t instanceCount);

    glm::vec2 getEntityScreenPosition(Entity);

    void buildSnapshot(ecs::Ecs_Datenbank &world, RenderSync &renderSync, double deltaTime);

    void renderallEntitiesOld();

private:

protected:
    std::map<std::pair<int, int>, Chunk *> chunks;

    RenderSync gRenderSync;


    Ecs_Datenbank &ecs_datenbank;
    Loaderloop &loaderloop_;

    Shader Entity_shader;
    Shader Glowing_shader;

    Camera camera;
    std::unique_ptr<Gameloop> updateLoop; // Update-Schleife für diese Welt

    Window *window = nullptr; // neu

    ThreadSafeQueue<ecs::Animation_to_GPU> animationLayer_to_GPU_Entity;
    std::vector<ecs::Animation_to_GPU> animationUpdates_;
    std::vector<LoadResult> readyCpuResults_;


    InputManager inputManager;


};
