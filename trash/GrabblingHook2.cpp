//
// Created by Konstantin on 06.12.2025.
/*

#include "GrabblingHook.h"

#include "Player.h"
#include "glm/glm.hpp"
#include <world/WorldBase.h>

#include "Abilities.h"
#include "core/utilities.h"


GrabblingHook::GrabblingHook(Entity &playerRef, Entity &targetRef, ecs::EcsDatenbank &ecs_datenbank, Camera &camera)
    : player(&playerRef),
      targetEntity(&targetRef),
      ecs_datenbank_(&ecs_datenbank),
      camera(&camera) {

    top = ecs_datenbank.entityManager.createEntity();
    CreateEntity::configureEntityandCreate(top,
                                           ecs_datenbank,
                                           "assets/objekte/pfeil.style",
                                           glm::vec3(-10, 0, 0),
                                           Rigidbody::Static()
              );
}

void GrabblingHook::grappleLogic(deltaTime) {
    // ✓ Verwende Weltpositionen
    glm::vec3 playerPos = ecs_datenbank_->transforms.getWorldTransformation(*player).position;

    float distance = glm::distance(grappleState.grapplePos, playerPos);
    glm::vec3 dir = (grappleState.grapplePos - playerPos);
    glm::vec3 normalizedDir = glm::normalize(dir);

    if (distance > 5.0f) {
        grappleState.grappleVel = normalizedDir * 150.0f;
    } else {
        grappleState.grappleVel = glm::vec3(0.0f);
        ecs_datenbank_->rigidbodies.get(*player).velocity = glm::vec3(0.0f);
        isPLayerAttached = false;
        input = true;
    }
}

void GrabblingHook::useAbility() {
    if (isPLayerAttached || isAbilityActive) return;

    Entity anchorEntity = *targetEntity;
    Entity playerEntity = *player;

    // ✓ Verwende Weltpositionen
    glm::vec3 playerPosition = ecs_datenbank_->transforms.getWorldTransformation(playerEntity).position;
    glm::vec3 anchorPosition = ecs_datenbank_->transforms.getWorldTransformation(anchorEntity).position;

    grappleState.grapplePos = anchorPosition;
    grappleState.isGrappleActive = true;
    isPLayerAttached = true;
    std::cout << "useAbility: " << isPLayerAttached << std::endl;

    ecs_datenbank_->rigidbodies.get(playerEntity).velocity = glm::vec3(0.0f);
    input = false;
    restLength = glm::length(anchorPosition - playerPosition);
}

void GrabblingHook::updateAbility(float deltaTime, RenderSnapshot &renderSnapShot) {
    ropeVertices.clear();
    ropeIndices.clear();


    grappleState.grapplePos = ecs_datenbank_->transforms.getWorldTransformation(*targetEntity).position;

    glm::vec3 playerPos = ecs_datenbank_->transforms.getWorldTransformation(*player).position;
    glm::vec3 targetPos = grappleState.grapplePos;


    cubicBezierDrawPoints(playerPos, targetPos);


    ropeIndicesCalculatePoints();

    MeshData mesh_data;
    mesh_data.vertices = ropeVertices;
    mesh_data.indices = ropeIndices;

    rope_vertex_builder_snapshot.buildSnapshot(mesh_data);

    ShaderType type = ShaderType::ROPE_SHADER;
    int textureId = -1;
    Render::addInstance(renderSnapShot, type, ropeMeshID, textureId);
}

void GrabblingHook::build_render_data(float deltaTime) {
    // Abilities::build_render_data(deltaTime, renderSnapShot);

    if (!isPLayerAttached) return;

    if (!rope_vertex_builder_snapshot.hasSnapshot()) return;
    const MeshData &mesh_data = rope_vertex_builder_snapshot.getSnapshot();
    createMeshForRope(mesh_data.vertices, mesh_data.indices);



}

int GrabblingHook::segmenteBerechenen(glm::vec3 start_point, glm::vec3 end_point) {
    glm::vec3 curveMidPoint = (start_point + end_point) * 0.5f;
    float cameraDistance = glm::length(camera->Position - curveMidPoint);

    // Grobe Bezier-Längenabschätzung
    float approximateCurveLength =
            glm::length(end_point - start_point) * 1.2f;

    // Segmentlänge abhängig von Kameradistanz
    float desiredWorldUnitsPerSegment =
            cameraDistance * 0.003f;

    // Segmentanzahl berechnen
    int segmentCount = static_cast<int>(
        approximateCurveLength / desiredWorldUnitsPerSegment
    );

    // Sicherheitsnetz
    return glm::clamp(segmentCount, 8, 500);
}


glm::vec2 uvCoord(int int1) {
    if (int1 % 4 == 0) {
        return glm::vec2(0.0f, 0.0f);
    }
    if (int1 % 4 == 1) {
        return glm::vec2(0.0f, 1.0f);
    }
    if (int1 % 4 == 2) {
        return glm::vec2(1.0f, 1.0f);
    }
    return glm::vec2(1.0f, 0.0f);
}

void GrabblingHook::testDrawCircle(
    float radius,
    int segmentCount
) {
    const glm::vec3 center(0.0f, 0.0f, 0.0f);
    const glm::vec3 upVector(0.0f, 1.0f, 0.0f);

    glm::vec3 lastPoint;

    for (int segmentIndex = 0; segmentIndex <= segmentCount; ++segmentIndex) {
        float t = static_cast<float>(segmentIndex) / segmentCount;
        float angle = t * glm::two_pi<float>();

        glm::vec3 currentPoint(
            std::cos(angle) * radius,
            0.0f,
            std::sin(angle) * radius
        );

        if (segmentIndex == 0) {
            lastPoint = currentPoint;
            continue;
        }

        // Tangente entlang des Kreises
        glm::vec3 curveDirection = glm::normalize(currentPoint - lastPoint);

        // Binormal für "Seildicke"
        glm::vec3 binormal = glm::normalize(glm::cross(curveDirection, upVector));

        float baseLength = 0.2f;

        int vertexIndex0 = segmentIndex * 2;
        int vertexIndex1 = segmentIndex * 2 + 1;

        ropeVertices.push_back(Vertex{
            lastPoint,
            uvCoord(vertexIndex0)
        });

        ropeVertices.push_back(Vertex{
            lastPoint + binormal * baseLength,
            uvCoord(vertexIndex1)
        });
        lastPoint = currentPoint;
    }
}

void GrabblingHook::cubicBezierDrawPoints(glm::vec3 startPoint, glm::vec3 endPoint) {
    glm::vec3 direction = endPoint - startPoint;
    float directionLength = glm::length(direction);
    glm::vec3 normalizedDirection = glm::normalize(direction);

    // Seitlicher Vektor (2D: z = 0 angenommen)
    glm::vec3 perpendicularOffset(
        -normalizedDirection.y,
        normalizedDirection.x,
        0.0f
    );

    // Kontrollpunkte
    glm::vec3 controlPoint1 =
            startPoint + normalizedDirection * (directionLength * 0.3f)
            + perpendicularOffset * (directionLength * 0.2f);

    glm::vec3 controlPoint2 =
            startPoint + normalizedDirection * (directionLength * 0.7f)
            + perpendicularOffset * (directionLength * -0.2f);

    glm::vec3 lastPoint = startPoint;

    const int segmentCount = segmenteBerechenen(startPoint, endPoint);


    for (int segmentIndex = 1; segmentIndex <= segmentCount; segmentIndex++) {
        float t = static_cast<float>(segmentIndex) / segmentCount;

        glm::vec3 currentPoint = cubicBezier(
            startPoint,
            controlPoint1,
            controlPoint2,
            endPoint,
            t
        );
        glm::vec3 delta = currentPoint - lastPoint;
        float deltaLength = glm::length(delta);

        if (deltaLength < 1e-6f) {
            continue;
        }


        glm::vec3 curveDirection = delta / deltaLength;

        glm::vec3 lookVector = vectorFromPointToPlane(lastPoint, camera->Position, camera->Front);
        //Todo was stimmt einfach den LookVector der Kamera nehmen oder prüfen ob der vector auf die ebene der kamera schaut
        //lookVector = -camera.Front;
        glm::vec3 binormal = glm::normalize(glm::cross(curveDirection, lookVector));

        // ---- Längenmodulation ----
        float baseLength = 1.f;

        // 0 an der Mitte, 1 an den Enden
        float centeredT = std::abs(2.0f * t - 1.0f); // [0,1], 0 in der Mitte
        float exponent = 0.5f; // < 1 => Mitte sehr steil
        float taperFactor = std::pow(centeredT, exponent);

        // oder: float taperFactor = std::abs(2.0f * t - 1.0f);


        float currentLength = baseLength * taperFactor;

        int int1 = segmentIndex * 2;
        int int2 = segmentIndex * 2 + 1;
        ropeVertices.push_back(Vertex{
            lastPoint,
            uvCoord(int1)
        });
        ropeVertices.push_back(Vertex{
            lastPoint + binormal * currentLength,
            uvCoord(int2)
        });
        lastPoint = currentPoint;
    }
}

void GrabblingHook::ropeIndicesCalculatePoints() {
    if (ropeVertices.size() < 4) return;  // Mindestens 2 Segmente nötig

    ropeIndices.reserve((ropeVertices.size() / 2 - 1) * 6);

    for (uint16_t i = 0; i < ropeVertices.size() / 2 - 1; ++i) {
        uint16_t base = i * 2;

        // Dreieck 1
        ropeIndices.push_back(base + 0);
        ropeIndices.push_back(base + 1);
        ropeIndices.push_back(base + 2);

        // Dreieck 2
        ropeIndices.push_back(base + 1);
        ropeIndices.push_back(base + 3);
        ropeIndices.push_back(base + 2);
    }
}

void GrabblingHook::createMeshForRope(
    const std::vector<Vertex> &ropeVertices,
    const std::vector<uint16_t> &ropeIndices) {

    if (ropeVertices.empty() || ropeIndices.empty()) {
        return; // oder Fehlerbehandlung
    }
    if (ropeMeshID == -1) {
        ropeMeshID = MeshLibrary::createMesh(ropeVertices, ropeIndices, true);
    } else {
        Mesh* mesh = MeshLibrary::get(ropeMeshID);
        if (mesh == nullptr) {
            // Mesh wurde gelöscht/ist ungültig, neu erstellen
            ropeMeshID = MeshLibrary::createMesh(ropeVertices, ropeIndices, true);
        } else {
            MeshLibrary::modifyMesh(ropeMeshID, ropeVertices, ropeIndices);
        }
    }
}


/*

 void New2DTextWorld::updateGrapple(float deltaTime) {
    auto &playerTransform = world.transforms.get(player);
    auto &playerRigidbody = world.rigidbodies.get(player);

    glm::vec3 playerPosition = playerTransform.position; // darf Kopie sein
    glm::vec3 &playerVelocity = playerRigidbody.velocity; // REFERENZ!

    glm::vec3 grapplePoint = playerGrapple.grapplePos;

    glm::vec3 vectorToGrapple = grapplePoint - playerPosition;
    float currentDistance = glm::length(vectorToGrapple);

    if (!playerGrapple.isGrappleActive || currentDistance <= 0.0001f) {
        return;
    }

    glm::vec3 directionToGrapple = vectorToGrapple / currentDistance; // sichere Normierung

    float stretch = currentDistance - restLength;
    if (stretch > 0.0f) {
        float velocityAlongRope = glm::dot(playerVelocity, directionToGrapple);

        glm::vec3 springForce = -stiffness * stretch * directionToGrapple;
        glm::vec3 dampingForce = -dampingFactor * velocityAlongRope * directionToGrapple;

        glm::vec3 totalHookForce = springForce + dampingForce;

        glm::vec3 hookAcceleration = totalHookForce; // mass = 1 angenommen
        playerVelocity += hookAcceleration * deltaTime; // wirkt jetzt WIRKLICH im Rigidbody
    }
}

void New2DTextWorld::DistanzConstraint() {
    if (!playerGrapple.isGrappleActive) return;

    auto &playerTransform = world.transforms.get(player);
    auto &playerRigidbody = world.rigidbodies.get(player);

    glm::vec3 &playerPosition = playerTransform.position; // REFERENZ
    glm::vec3 &playerVelocity = playerRigidbody.velocity; // REFERENZ
    glm::vec3 grapplePoint = playerGrapple.grapplePos;

    glm::vec3 vectorToGrapple = grapplePoint - playerPosition;
    float currentDistance = glm::length(vectorToGrapple);

    if (currentDistance <= 0.0001f) return;

    glm::vec3 directionToGrapple = vectorToGrapple / currentDistance;

    float maxRopeLength = 100.0f;
    if (currentDistance > maxRopeLength) {
        glm::vec3 correctedPosition = grapplePoint - directionToGrapple * maxRopeLength;
        playerPosition = correctedPosition; // direkt zurück in Transform

        float vAlongRope = glm::dot(playerVelocity, directionToGrapple);
        if (vAlongRope > 0.0f) {
            playerVelocity -= vAlongRope * directionToGrapple;
        }
    }
}
 */
