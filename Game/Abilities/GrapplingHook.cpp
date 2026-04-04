#include "GrapplingHook.h"

#include "../Player.h"
#include "core/utilities.h"
#define GLM_ENABLE_EXPERIMENTAL
#include <glm/gtx/rotate_vector.hpp>

#include "Abilities.h"
#include "Physiks/PhysiksSystem.h"


GrapplingHook::GrapplingHook(Entity &playerRef, Entity &targetRef, ecs::EcsDatenbank &ecs_datenbank, Camera &camera, WorldBase &world)
    : player(&playerRef),
      targetEntity(&targetRef),
      ecs_datenbank_(&ecs_datenbank),
      camera(&camera) {

    hookHead = ecs_datenbank.entityManager.createEntity();
    CreateEntity::loadEntity_Option(hookHead, "assets/objekte/pfeil.option", glm::vec3(0));
    world.forceLoad();

    // direkt ausblenden ohne cancel()-Guard
    ecs_datenbank.colliders.setActive(hookHead, false);
    ecs_datenbank.mesh_key.setActive(hookHead, false);
    ecs_datenbank.mesh_handle.setActive(hookHead, false);
}

void GrapplingHook::hitTarget() {
    glm::vec3 anchorPos = ecs_datenbank_->transforms.getWorldTransformation(hookTarget).position;
    glm::vec3 playerPos = ecs_datenbank_->transforms.getWorldTransformation(*player).position;

    playerPos += anchorPos + glm::vec3(0,5,0);
    ecs_datenbank_->transforms.getWorldTransformation(*player).position = playerPos;

    ecs_datenbank_->rigidbodies.get(*player).velocity.y += JUMP_FORCE * 1.4;

    if (ecs_datenbank_->animation.has(*player)) {
        auto &anim = ecs_datenbank_->animation.get(*player);
        anim.defaultClipName = "jump_fall";
        anim.currentClipName = "air_spin";
        anim.currentTime = 0.0f;
    }
}

void GrapplingHook::checkPlayerCollision() {
    //Todo hier eigentlich collisionchecken
    glm::vec3 playerPos = ecs_datenbank_->transforms.getWorldTransformation(*player).position;
    glm::vec3 anchorPos = ecs_datenbank_->transforms.getWorldTransformation(hookTarget).position;
    if (glm::distance(playerPos, anchorPos) < 0.5f) {
        cancel();
        if (ecs_datenbank_->animation.has(*player)) {
            auto &anim = ecs_datenbank_->animation.get(*player);
            anim.defaultClipName = "jump_fall";
            anim.currentClipName = "air_spin";
            anim.currentTime = 0.0f;
        }
    }
}

bool GrapplingHook::checkHookHeadCollision() {
    glm::vec3 anchorPos = ecs_datenbank_->transforms.getWorldTransformation(hookTarget).position;
    glm::vec3 topPos    = ecs_datenbank_->transforms.getWorldTransformation(hookHead).position;

    // Ziel erreicht → anheften
    if (glm::distance(anchorPos, topPos) < 0.5f) {
        ishookHeadAttached = true;
        return true;
    }

    // Wand getroffen (Player explizit ausschließen, da hookHead dort startet)
    if (ecs_datenbank_->collidesWithAny(hookHead)) {
        Entity playerEntity = *player;
        if (!ecs_datenbank_->collides(hookHead, playerEntity)) {
            cancel();
            return true;
        }
    }

    return false;
}

void GrapplingHook::useAbility() {
    if (targetEntity == nullptr) {
        return; // kein Target → Ability nicht ausführen
    }

    if (isAbilityActive) return;
    hookTarget = *targetEntity;

    ecs_datenbank_->colliders.setActive(hookHead, true);
    ecs_datenbank_->mesh_key.setActive(hookHead, true);

    //prüfe ob herachie besteht
    if (ecs_datenbank_->parents.has(hookTarget) && (ecs_datenbank_->parents.get(hookTarget).parent == *player)) {
        return;
        }

    // prüfe ob TargetEntity gleich Entity
    if (hookTarget == *player) return;
    //Todo wenn player is offGround gravity movement disablen und graviation
    originalDistance = glm::distance(ecs_datenbank_->transforms.getWorldTransformation(*player).position, ecs_datenbank_->transforms.getWorldTransformation(hookTarget).position);

    //velocity und input resetet damit man währendessen nichts machen kann
    ecs_datenbank_->rigidbodies.get(*player).velocity = glm::vec3(0.0f);
    ecs_datenbank_->rigidbodies.get(*player).useGravity = false;
    input = false;
    isAbilityActive = true;
    ecs_datenbank_->transforms.get(hookHead).position = ecs_datenbank_->transforms.get(*player).position;

    distance30Percent =  originalDistance * curveMaxPercent;
    float timeToReach30Percent = distance30Percent / hookHead_speed;
    gradPerSecond = 45.0f / (timeToReach30Percent);
    scalarPerSecond = scalarVectorLength / (timeToReach30Percent);

    // Reset
    rotateFactor = 0.0f;
    scalarFactor = 0.0f;






}

void GrapplingHook::updateMeshVertex(float delta_time, RenderSnapshot &renderSnapShot) {
    if (!isPlayerAttached && !isAbilityActive) return;

    ropeVertices.clear();
    ropeIndices.clear();



    glm::vec3 playerPos = ecs_datenbank_->transforms.getWorldTransformation(*player).position;
    glm::vec3 targetPos = ecs_datenbank_->transforms.getWorldTransformation(hookHead).position;


    cubicBezierDrawPoints(playerPos, targetPos, delta_time);
    ropeIndicesCalculatePoints();

    MeshData mesh_data;
    mesh_data.vertices = ropeVertices;
    mesh_data.indices = ropeIndices;
    rope_vertex_builder_snapshot.buildSnapshot(mesh_data);

    ShaderType type = ShaderType::ROPE_SHADER;
    int textureId = 1;
    Update::addInstance(renderSnapShot, type, ropeMeshID, textureId);
}

void GrapplingHook::updateAbility(float deltaTime, RenderSnapshot &renderSnapShot) {

    if (targetEntity == nullptr) {
        return; // kein Target → Ability nicht ausführen
    }
    grappleLogic(deltaTime);
    updateMeshVertex(deltaTime, renderSnapShot);
}

void GrapplingHook::grappleLogic(float deltaTime) {

    if (!isAbilityActive) return;
    if (!ecs_datenbank_->transforms.has(hookTarget)) {
        cancel();
        return;
    }
    glm::vec3 playerPos = ecs_datenbank_->transforms.getWorldTransformation(*player).position;
    glm::vec3 anchorPos = ecs_datenbank_->transforms.getWorldTransformation(hookTarget).position;
    glm::vec3 topPos = ecs_datenbank_->transforms.getWorldTransformation(hookHead).position;

    glm::vec3 toTarget = anchorPos - topPos;
    if (glm::length(toTarget) > 0.01f) {
        glm::vec3 dir = glm::normalize(toTarget);
        float angle = std::atan2(dir.y, dir.x);
        ecs_datenbank_->transforms.get(hookHead).rotation = glm::angleAxis(angle, glm::vec3(0.f, 0.f, 1.f));
    }

    if (glm::distance(anchorPos, playerPos) < minDistance) {
        cancel();
        hitTarget();
        return;
    }

    if (!ishookHeadAttached) {
        // hookHead vorausschicken
        glm::vec3 toAnchor = anchorPos - topPos;
        float distToAnchor = glm::length(toAnchor);

        if (distToAnchor > 0.01f) { // Vermeidung von Division durch 0
            glm::vec3 newTopPos = topPos + glm::normalize(toAnchor) * hookHead_speed * deltaTime;

            // Überschreitet die Hook die maximale Länge?
            if (glm::distance(newTopPos, playerPos) > maxRopeLength) {
                cancel();
                return;
            }

            ecs_datenbank_->transforms.setWorldPosition(hookHead, newTopPos);
            checkHookHeadCollision(); // Setzt ishookHeadAttached bei Kontakt
        }
    } else if (!isPlayerAttached) {
        if (ecs_datenbank_->animation.has(*player)) {
            auto &anim = ecs_datenbank_->animation.get(*player);
            if (anim.currentClipName != "wall_slide") {
                anim.defaultClipName = "wall_slide";
                anim.currentClipName = "wall_slide";
                anim.currentTime = 0.0f;
            }
        }
        glm::vec3 toAnchor = anchorPos - playerPos;
        glm::vec3 newPlayerPos = playerPos + glm::normalize(toAnchor) * hookHead_speed * deltaTime;

        ecs_datenbank_->transforms.setWorldPosition(*player, newPlayerPos);
        checkPlayerCollision(); // Event + evtl. abbruch()
    }
}
void GrapplingHook::cancel() {
    if (!isAbilityActive) return;

    // Zustand zurücksetzen
    isAbilityActive = false;
    ishookHeadAttached = false;
    isPlayerAttached = false;

    // Input wieder aktivieren
    input = true;

    // HookHead zurück zur Startposition (optional, je nach gewünschtem Verhalten)
    // Option 1: Unsichtbar machen oder an Player anhängen
    //Todo hookHead unsichtbar machen oderso
    //ecs_datenbank_->transforms.get(hookHead).position = glm::vec3(0.0f);

    // Option 2: Wenn hookHead ein visuelles Objekt bleiben soll:
    ecs_datenbank_->transforms.get(hookHead) = ecs_datenbank_->transforms.get(*player);

    // Physik-Velocity optional wiederherstellen (oder bei 0 lassen)
    ecs_datenbank_->rigidbodies.get(*player).velocity = glm::vec3(0.0f);
    ecs_datenbank_->rigidbodies.get(*player).useGravity = true;

    if (ecs_datenbank_->animation.has(*player)) {
        auto &anim = ecs_datenbank_->animation.get(*player);
        anim.defaultClipName = "idle";
        anim.currentClipName = "idle";
        anim.currentTime = 0.0f;
    }

    // Optional: TargetEntity-Referenz löschen
    // targetEntity = nullptr;

    ecs_datenbank_->colliders.setActive(hookHead, false);
    ecs_datenbank_->mesh_key.setActive(hookHead, false);
    ecs_datenbank_->mesh_handle.setActive(hookHead, false);

}

void GrapplingHook::build_render_data(float deltaTime) {
    // Abilities::build_render_data(deltaTime, renderSnapShot);

    if (!isPlayerAttached && !isAbilityActive) return;

    if (!rope_vertex_builder_snapshot.hasSnapshot()) return;
    const MeshData &mesh_data = rope_vertex_builder_snapshot.getSnapshot();
    createMeshForRope(mesh_data.vertices, mesh_data.indices);
}

int GrapplingHook::segmenteBerechenen(glm::vec3 start_point, glm::vec3 end_point) {
    glm::vec3 curveMidPoint = (start_point + end_point) * 0.5f;
    float cameraDistance = glm::length(camera->Position - curveMidPoint);

    // Grobe Bezier-Längenabschätzung
    float approximateCurveLength =
            glm::length(end_point - start_point) * 1.2f;

    // Segmentlänge abhängig von Kameradistanz
    float desiredWorldUnitsPerSegment =
            std::max(cameraDistance * 0.003f, 0.01f);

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


void GrapplingHook::cubicBezierDrawPoints(glm::vec3 startPoint, glm::vec3 endPoint, float deltaTime) {
    glm::vec3 lookVector = glm::normalize(-camera->Front);
    glm::vec3 direction = endPoint - startPoint;
    float directionLength = glm::length(direction);
    glm::vec3 normalizedDirection = glm::normalize(direction);

    // Berechne zurückgelegte Distanz
    float currentDistance = originalDistance - directionLength;
    float distance30Percent = originalDistance * curveMaxPercent;

    if (currentDistance < distance30Percent) {
        // Phase 1: Von 0° bis 45° (0 bis 30% der Strecke)
        rotateFactor += gradPerSecond * deltaTime;
        scalarFactor += scalarPerSecond * deltaTime;

        // Begrenze auf Maximum
        rotateFactor = glm::min(rotateFactor, 45.0f);
        scalarFactor = glm::min(scalarFactor, scalarVectorLength);
    } else {
        // Phase 2: Von 45° zurück zu 0° (30% bis 100% der Strecke)
        rotateFactor -= gradPerSecond * deltaTime;
        scalarFactor -= scalarPerSecond * deltaTime;

        // Begrenze auf Minimum
        rotateFactor = glm::max(rotateFactor, 0.0f);
        scalarFactor = glm::max(scalarFactor, 0.0f);
    }

    // Rotiere nur wenn rotateFactor > 0
    glm::vec3 sidewaysOffset;
    if (rotateFactor > 0.0f) {
        sidewaysOffset = glm::rotate(normalizedDirection, glm::radians(rotateFactor), lookVector);
    } else {
        sidewaysOffset = glm::vec3(0.0f);  // Keine Rotation = gerade Linie
    }

    // Kontrollpunkte
    glm::vec3 controlPoint1 =
        startPoint
        + normalizedDirection * (directionLength * 0.3f)
        + sidewaysOffset * scalarFactor;

    glm::vec3 controlPoint2 =
        startPoint
        + normalizedDirection * (directionLength * 0.7f)
        - sidewaysOffset * scalarFactor;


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

        glm::vec3 crossResult = glm::cross(curveDirection, lookVector);
        if (glm::length(crossResult) < 1e-4f) {
            crossResult = glm::cross(curveDirection, camera->Up);
            if (glm::length(crossResult) < 1e-4f) {
                crossResult = glm::cross(curveDirection, camera->Right);
            }
        }
        glm::vec3 binormal = glm::normalize(crossResult);

        // ---- Längenmodulation ----


        // 0 an der Mitte, 1 an den Enden
        float centeredT = std::abs(2.0f * t - 1.0f); // [0,1], 0 in der Mitte
        float exponent = 0.5f; // < 1 => Mitte sehr steil
        float taperFactor = std::pow(centeredT, exponent);

        // oder: float taperFactor = std::abs(2.0f * t - 1.0f);


        float currentLength = ropeWidth * taperFactor;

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

void GrapplingHook::ropeIndicesCalculatePoints() {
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

void GrapplingHook::createMeshForRope(
    const std::vector<Vertex> &ropeVertices,
    const std::vector<uint16_t> &ropeIndices) {
    if (ropeVertices.empty() || ropeIndices.empty()) {
        return; // oder Fehlerbehandlung
    }
    if (ropeMeshID == -1) {
        ropeMeshID = MeshLibrary::createMesh(ropeVertices, ropeIndices, true);
    } else {
        Mesh* mesh = MeshLibrary::getMesh(ropeMeshID);
        if (mesh == nullptr) {
            // Mesh wurde gelöscht/ist ungültig, neu erstellen
            ropeMeshID = MeshLibrary::createMesh(ropeVertices, ropeIndices, true);
        } else {
            MeshLibrary::modifyMesh(ropeMeshID, ropeVertices, ropeIndices);
        }
    }
}




