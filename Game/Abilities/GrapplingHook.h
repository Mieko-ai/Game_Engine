//
// Created by Konstantin on 06.12.2025.
//

#ifndef GAME_ENVIROMENT_GRABBLINGHOOK_H
#define GAME_ENVIROMENT_GRABBLINGHOOK_H
#include "Abilities.h"
#include "core/Camera.h"
#include "ecs/EcsDatenbank.h"
#include "world/WorldBase.h"

struct GrappleState {
    glm::vec3 grappleVel = glm::vec3(0.0f);
    glm::vec3 grapplePos = glm::vec3(0.0f);
};

struct renderRopeData {
    bool isDrawn = true;
    std::vector<glm::vec3> ropeVertices;
};


class GrapplingHook : public Abilities{
public:
    GrapplingHook(Entity& playerRef, Entity& targetRef, ecs::EcsDatenbank &ecs_datenbank, Camera &camera);


    GrapplingHook(Entity &playerRef, Entity &targetRef, ecs::EcsDatenbank &ecs_datenbank, Camera &camera,
                  WorldBase_old &world);

    void hitTarget(glm::vec3 pullDirection);

    void grappleLogic(float deltaTime);

    void cancel(bool resetVelocity = true);

    void useAbility() override;

    void updateMeshVertex(float delta_time, RenderSnapshot &renderSnapShot);

    void updateAbility(float deltaTime, RenderSnapshot &renderSnapShot) override;
    void build_render_data(float deltaTime) override;
private:
    Entity* targetEntity;
    Entity* player;
    Camera* camera;
    ecs::EcsDatenbank* ecs_datenbank_;



//Ungenutzte Variabeln um grabbling hook smoother zu gestallten
    const float restLength = 5;           // beim Aufprall gespeichert
    const float stiffness = 80.0f;        // wie stark die Feder zieht (Hook Stärke)
    const float dampingFactor = 8.0f;     // wie stark “Geschwindigkeit entlang des Seils” gedämpft wird

    const float targetSpeed = 150.0f;
    const float acceleration = 10.0f;     // langsame Änderung




//Grabble Logic
    enum class GrapplePhase { HookFlying, PlayerPulled };

    Entity hookHead;
    Entity hookTarget;
    const float hookHead_speed = 30.f;
    GrapplePhase phase = GrapplePhase::HookFlying;

    const float minDistance = 2.0f;
    const float maxRopeLength = 20.0f;
    const float hookHeadSafeDistance = 2.5f; // Mindestdistanz bevor Wandkollision geprüft wird
    static constexpr float maxAbilityDuration = 10.0f;

    glm::vec3 hookHeadStartPos = glm::vec3(0.0f);
    glm::vec3 lockedAnchorPos = glm::vec3(0.0f); // eingefroren beim Attach
    float currentHookAngle = 0.0f;               // für Rotations-Smoothing
    float abilityTimeout = 0.0f;
    bool pendingJump = false;
    bool firstPulledFrame = false;


    bool checkHookHeadCollision();

    Entity attackboxEntity = kInvalidEntity;
    void spawnAttackbox();
    void destroyAttackbox();


    float originalDistance = 0.0f;
    float gradPerSecond = 1.0f;
    float scalarPerSecond = 0.0f;
    float distance30Percent = 0.f;
    float percent60 = 0.f;

    float rotateFactor = 0.0f;
    float scalarFactor = 0.0f;

    const float curveMaxPercent = 0.3f;   // Bei 30% maximale Krümmung
    const float scalarVectorLength = 10.0f;
    const float ropeWidth = 0.2f;

//Render data und logik

    MeshID ropeMeshID = -1;
    SnapshotBuilder<MeshData> rope_vertex_builder_snapshot;
    std::vector<uint16_t> ropeIndices;
    std::vector<Vertex> ropeVertices;


    void cubicBezierDrawPoints(glm::vec3 startPoint, glm::vec3 endPoint, float deltaTime);
    void ropeIndicesCalculatePoints();
    void createMeshForRope(const std::vector<Vertex> &ropeVertices, const std::vector<uint16_t> &ropeIndices);

    void showHookHead();

    void hideHookHead();

    int segmenteBerechenen(glm::vec3 start_point, glm::vec3 end_point);
};


#endif //GAME_ENVIROMENT_GRABBLINGHOOK_H