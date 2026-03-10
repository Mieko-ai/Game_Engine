#pragma once
#include <vector>
#include <memory>
#include <map>
#include <utility>

#include "core/Loaderloop.h"
#include "core/Camera.h"
#include "core/GameLoop.h"
#include "core/SnapshotBuilder.h"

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
    int animationFrameIndex;
};


struct InstanceBucket {
    std::vector<Instance3D> instances;
};

using TextureBuckets = std::unordered_map<TextureHandle, InstanceBucket>;
using MeshBuckets = std::unordered_map<MeshID, TextureBuckets>;
using ShaderBuckets = std::unordered_map<ShaderType, MeshBuckets>;

struct RenderSnapshot {
    ShaderBuckets shaderBuckets;
    double deltaTime = 0;
};

struct BoxMesh {
    glm::vec3 topRightBehind;
    glm::vec3 topLeftBehind;
    glm::vec3 bottomLeftBehind;
    glm::vec3 bottomRightBehind;
    glm::vec3 topRight;
    glm::vec3 topLeft;
    glm::vec3 bottomLeft;
    glm::vec3 bottomRight;
};

struct SphereMesh {
    glm::vec3 position;
    float radius;
};

struct LineVerticesSnapshotContent {
    bool isShown = true;
    std::vector<glm::vec3> lineVertices;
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

    void updateLoader();

    void physik(float delta_time, Entity entity);

    void uploadHitBoxenInLineVertices();

    void buildSnapShot();

    virtual void update(float deltaTime);

    bool buildInstanceForEntity(Entity entity, Instance3D &outInstance, const EcsDatenbank &world);

    void updateAllAnimationsAndApply(double deltaTime);


    //World
    virtual Chunk *getChunk(int cx, int cz);

    virtual void loadChunk(int cx, int cz);


    virtual void renderChunks();


    //Render
    virtual void render(double deltaTime);

    void drawBatch(const Mesh &meshRef, const std::vector<Instance3D> &instanceBuffer);

    void drawHitBox(const std::vector<glm::vec3> & vecs);





    void renderHitBoxen();

    void renderEntities();

    void renderFrameBigger();

    void drawInstanced(const std::vector<Instance3D> &instanceBuffer, const Mesh *meshRef);

    void bindMesh(MeshID mesh_id);

    void addExampleSprites();

    void uploadInstances(unsigned int vboInstances, const Instance3D *instanceData, size_t instanceCount);

    glm::vec2 getEntityScreenPosition(Entity);

    void addEntitiesToRenderSnapshot(ecs::EcsDatenbank &world, double deltaTime);


    void renderallEntitiesOld();

    EcsDatenbank &get_EcsDatenbank();

protected:
    EcsDatenbank ecs_datenbank;
    Window &window;

    std::map<std::pair<int, int>, Chunk *> chunks;
    RenderSnapshot stagingRenderSnapshot;
    SnapshotBuilder<RenderSnapshot> renderSnapShot;


    Loaderloop loaderloop_;


    Camera camera;
    std::unique_ptr<GameLoop> updateLoop; // Update-Schleife für diese Welt


    ThreadSafeQueue<ecs::Animation_to_GPU> animationLayer_to_GPU_Entity;
    std::vector<ecs::Animation_to_GPU> animationUpdates_;
    std::vector<LoadResult> readyCpuResults_;


    InputManager inputManager;

    bool addEntityToSnapshot(EcsDatenbank &world, Entity entity, RenderSnapshot &writeSnapshot);

    int resolveTextureId(EcsDatenbank &world, Entity entityId);

    void insertIntoBucket(RenderSnapshot &snapshot, ShaderType shaderId, MeshID meshId, int textureId,
                          const Instance3D &instanceData);

    bool showHitboxes = true;

    LineVerticesSnapshotContent globalLineVerticesSnapshotContent;
    SnapshotBuilder<LineVerticesSnapshotContent> lineVerticesSnapShot;


};
