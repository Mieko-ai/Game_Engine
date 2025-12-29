#pragma once
#include <string>
#include <vector>
#include <memory>
#include <map>
#include <utility>
#include <atomic>

#include "core/Loaderloop.h"
#include "core/Camera.h"
#include "core/GameLoop.h"
#include "core/SnapshotBuilder.h"

#include "Render/Shader.h"
#include "Render/Window.h"

#include "ecs/EcsDatenbank.h"
#include "Ecs/EntityManager.h"

#include "Resources/InputManager.h"
#include "Resources/ShaderLibary.h"
#include "Resources/MeshLibrary.h"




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






class WorldBase {
public:
    WorldBase(Window &window);

    void stop();

    virtual ~WorldBase();

    // Muss von abgeleiteten Welten implementiert werden

    //Update
    //Ecs
     virtual void setUpWorld();


    void startUpdateLoop();
    void physik(float delta_time, Entity entity);
    virtual void update(float deltaTime);
    bool buildInstanceForEntity(ecs::Entity entity, Instance3D &outInstance, const EcsDatenbank &world);

    void updateAllAnimationsAndApply(double deltaTime);




    //World
    virtual Chunk *getChunk(int cx, int cz);
    virtual void loadChunk(int cx, int cz);
    virtual void renderChunks();



    //Render

    void drawBatch(const Mesh &meshRef, const std::vector<Instance3D> &instanceBuffer);
    void renderAllEntities(double deltaTime); // oder ohne virtual
    void renderFrame();

    void renderFrameBigger();

    void drawInstanced(const std::vector<Instance3D> &instanceBuffer, const Mesh *meshRef);

    void bindMesh(MeshID mesh_id);

    void addExampleSprites();
    void uploadInstances(unsigned int vboInstances, const Instance3D *instanceData, size_t instanceCount);

    glm::vec2 getEntityScreenPosition(Entity);

    void buildSnapshot(ecs::EcsDatenbank &world, double deltaTime);


    void renderallEntitiesOld();

    EcsDatenbank & get_EcsDatenbank();

protected:
    std::map<std::pair<int, int>, Chunk *> chunks;

    SnapshotBuilder<RenderSnapshot> renderSnapShot;

    EcsDatenbank ecs_datenbank;
    Loaderloop loaderloop_;


    Camera camera;
    std::unique_ptr<GameLoop> updateLoop; // Update-Schleife für diese Welt

    Window &window;


    ThreadSafeQueue<ecs::Animation_to_GPU> animationLayer_to_GPU_Entity;
    std::vector<ecs::Animation_to_GPU> animationUpdates_;
    std::vector<LoadResult> readyCpuResults_;


    InputManager inputManager;

    bool addEntityToSnapshot(EcsDatenbank &world, Entity entity, RenderSnapshot &writeSnapshot);

    int resolveTextureId(EcsDatenbank &world, Entity entityId);

    void insertIntoBucket(RenderSnapshot &snapshot, ShaderType shaderId, MeshID meshId, int textureId,
                          const Instance3D &instanceData);
};
