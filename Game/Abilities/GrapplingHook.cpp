#include "GrapplingHook.h"
#include "Resources/CreateEntity.h"

#include "../Player.h"
#include "core/utilities.h"
#define GLM_ENABLE_EXPERIMENTAL
#include <glm/gtx/rotate_vector.hpp>

#include "Abilities.h"
#include "Physiks/PhysiksSystem.h"

bool checkEntityComponents(const char * str, Entity player, EcsDatenbank * ecs_datenbank);

GrapplingHook::GrapplingHook(Entity &playerRef, Entity &targetRef, ecs::EcsDatenbank &ecs_datenbank, Camera &camera, WorldBase &world)
    : player(&playerRef),
      targetEntity(&targetRef),
      ecs_datenbank_(&ecs_datenbank),
      camera(&camera) {

    hookHead = ecs_datenbank.entityManager.createEntity();
    CreateEntity::loadEntity_withStyleTag(hookHead, "assets/objekte/pfeil.option", glm::vec3(0));
    world.forceLoad();

    hideHookHead();
}

GrapplingHook::GrapplingHook(Entity &playerRef, Entity &targetRef, ecs::EcsDatenbank &ecs_datenbank, Camera &camera)
    : player(&playerRef),
      targetEntity(&targetRef),
      ecs_datenbank_(&ecs_datenbank),
      camera(&camera) {

    hookHead = ecs_datenbank.entityManager.createEntity();
    CreateEntity::loadEntity_withStyleTag(hookHead, "assets/objekte/pfeil.option", glm::vec3(0));
    // Caller must call forceLoad() after construction to load the hookHead mesh.

    hideHookHead();
}

void GrapplingHook::hitTarget(glm::vec3 pullDirection) {
    ecs_datenbank_->transforms.get(*player).position = lockedAnchorPos + glm::vec3(0, 0.5f, 0);
    // velocity.y wird im nächsten Frame gesetzt (pendingJump), nachdem wallCollision
    // den Spieler aus dem Ziel-Solid herausgeschoben hat — sonst nullt onEnterSolidPushEntityOut sie
    pendingJump = true;

    if (ecs_datenbank_->animation.has(*player) && !ecs_datenbank_->animation.isDeathActive(*player)) {
        ecs_datenbank_->animation.setLoop(*player, "jump_fall");
        ecs_datenbank_->animation.playOneShot(*player, "air_spin");
    }
}


bool GrapplingHook::checkHookHeadCollision() {
    glm::vec3 anchorPos = ecs_datenbank_->transforms.getWorldTransformation(hookTarget).position;
    glm::vec3 topPos    = ecs_datenbank_->transforms.getWorldTransformation(hookHead).position;

    // Ziel erreicht → Signal an Caller (Bug 17: Caller kontrolliert State-Übergang)
    if (glm::distance(anchorPos, topPos) < 0.5f) {
        return true;
    }

    // Wand getroffen — erst prüfen wenn hookHead weit genug vom Startpunkt weg ist
    // (verhindert false cancel durch Kollisionsdaten vom vorherigen Frame am Startpunkt)
    if (glm::distance(topPos, hookHeadStartPos) > hookHeadSafeDistance) {
        if (ecs_datenbank_->collidesWithAny(hookHead)) {
            if (!ecs_datenbank_->collides(hookHead, *player)) {
                cancel(true);
                return true;
            }
        }
    }

    return false;
}

void GrapplingHook::spawnAttackbox() {
    if (attackboxEntity != kInvalidEntity) return; //Schutz gegen Doppel-Spawn
    attackboxEntity = ecs_datenbank_->entityManager.createEntity();

    auto &playerTransform = ecs_datenbank_->transforms.get(*player);
    ecs::Transformation t;
    t.position = playerTransform.position;
    ecs_datenbank_->transforms.insert(attackboxEntity, t);

    ecs::CollisionBody attackbox(LAYER_PLAYER, LAYER_ENTITY, ColliderType::Attackbox);
    Sphere sphere;
    sphere.radius = 2.f;
    sphere.offset = glm::vec3(0.f);
    attackbox.spheres.push_back(sphere);
    ecs_datenbank_->colliders.insert(attackboxEntity, std::move(attackbox));
}

void GrapplingHook::destroyAttackbox() {
    if (attackboxEntity == kInvalidEntity) return;
    ecs_datenbank_->destroyEntity(attackboxEntity);
    attackboxEntity = kInvalidEntity;
}


void GrapplingHook::useAbility() {
    if (targetEntity == nullptr) return;
    if (isAbilityActive) return;

    hookTarget = *targetEntity;

    if (ecs_datenbank_->parents.has(hookTarget) && ecs_datenbank_->parents.get(hookTarget).parent == *player) return;
    if (hookTarget == *player) return;

    // Nur Komponenten aktivieren, die wirklich existieren
    showHookHead();

    if (!ecs_datenbank_->transforms.has(*player)) return;
    if (!ecs_datenbank_->rigidbodies.has(*player)) return;
    if (!ecs_datenbank_->transforms.has(hookTarget)) return;
    if (!ecs_datenbank_->transforms.has(hookHead)) return;

    originalDistance = glm::distance(
        ecs_datenbank_->transforms.getWorldTransformation(*player).position,
        ecs_datenbank_->transforms.getWorldTransformation(hookTarget).position
    );

    ecs_datenbank_->rigidbodies.get(*player).velocity = glm::vec3(0.0f);
    ecs_datenbank_->rigidbodies.get(*player).useGravity = false;

    input = false;
    isAbilityActive = true;

    ecs_datenbank_->transforms.get(hookHead).position = ecs_datenbank_->transforms.get(*player).position;

    distance30Percent = originalDistance * curveMaxPercent;
    float timeToReach30Percent = distance30Percent / hookHead_speed;
    gradPerSecond = 45.0f / timeToReach30Percent;
    scalarPerSecond = scalarVectorLength / timeToReach30Percent;

    rotateFactor = 0.0f;
    scalarFactor = 0.0f;
    hookHeadStartPos = ecs_datenbank_->transforms.get(*player).position;
    lockedAnchorPos = glm::vec3(0.0f);
    currentHookAngle = 0.0f;
    phase = GrapplePhase::HookFlying;
    abilityTimeout = maxAbilityDuration;
}

void GrapplingHook::updateMeshVertex(float delta_time, RenderSnapshot &renderSnapShot) {
    if (!isAbilityActive) return;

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
    if (pendingJump) {
        ecs_datenbank_->rigidbodies.get(*player).velocity.y = JUMP_FORCE * 1.2f;
        pendingJump = false;
    }

    if (targetEntity == nullptr) return;
    grappleLogic(deltaTime);
    updateMeshVertex(deltaTime, renderSnapShot);
}

void GrapplingHook::grappleLogic(float deltaTime) {
    if (!isAbilityActive) return;
    if (!ecs_datenbank_->transforms.has(hookTarget)) {
        cancel(true);
        return;
    }

    abilityTimeout -= deltaTime;
    if (abilityTimeout <= 0.0f) {
        cancel(true);
        return;
    }

    glm::vec3 playerPos = ecs_datenbank_->transforms.getWorldTransformation(*player).position;
    glm::vec3 anchorPos = ecs_datenbank_->transforms.getWorldTransformation(hookTarget).position;
    glm::vec3 topPos    = ecs_datenbank_->transforms.getWorldTransformation(hookHead).position;

    if (phase == GrapplePhase::HookFlying) {
        glm::vec3 toAnchor = anchorPos - topPos;
        float distToAnchor = glm::length(toAnchor);

        // Rotation des HookHead mit Smoothing
        if (distToAnchor > 0.01f) {
            glm::vec3 dir = toAnchor / distToAnchor;
            float targetAngle = std::atan2(dir.y, dir.x);
            float angleDiff = targetAngle - currentHookAngle;
            // Kürzesten Weg wählen (wrap um ±π)
            while (angleDiff >  glm::pi<float>()) angleDiff -= glm::two_pi<float>();
            while (angleDiff < -glm::pi<float>()) angleDiff += glm::two_pi<float>();
            currentHookAngle += angleDiff * glm::min(1.0f, 15.0f * deltaTime);
            ecs_datenbank_->transforms.get(hookHead).rotation =
                glm::angleAxis(currentHookAngle, glm::vec3(0.f, 0.f, 1.f));
        }

        if (distToAnchor < 0.01f) {
            // Hook ist bereits am Ziel → Anker einfrieren
            lockedAnchorPos = anchorPos;
            phase = GrapplePhase::PlayerPulled;
            firstPulledFrame = true;
            spawnAttackbox();
            return;
        }

        // Seillänge prüfen (vor Bewegung, mit aktuellen Positionen)
        if (glm::distance(topPos, playerPos) > maxRopeLength) {
            cancel(true);
            return;
        }

        // Overshoot-Schutz — Hook überspringt Ziel nicht mehr
        float step = hookHead_speed * deltaTime;
        float actualStep = glm::min(step, distToAnchor);
        glm::vec3 newTopPos = topPos + (toAnchor / distToAnchor) * actualStep;

        ecs_datenbank_->transforms.setWorldPosition(hookHead, newTopPos);

        bool hitSomething = checkHookHeadCollision();
        if (!isAbilityActive) return;

        if (hitSomething) {
            // Bug 3: Anker bei Attach einfrieren — ab jetzt kein Re-Read des Targets mehr
            lockedAnchorPos = anchorPos;
            phase = GrapplePhase::PlayerPulled;
            firstPulledFrame = true;
            spawnAttackbox();
        }

    } else if (phase == GrapplePhase::PlayerPulled) {
        // Bug 4: hookHead bleibt am eingefrorenen Ankerpunkt — nicht frei beweglich
        ecs_datenbank_->transforms.setWorldPosition(hookHead, lockedAnchorPos);

        // Attackbox dem Spieler folgen lassen
        if (attackboxEntity != kInvalidEntity && ecs_datenbank_->transforms.has(attackboxEntity)) {
            ecs_datenbank_->transforms.get(attackboxEntity).position =
                ecs_datenbank_->transforms.get(*player).position;
        }

        if (ecs_datenbank_->animation.has(*player)) {
            auto &anim = ecs_datenbank_->animation.get(*player);
            if (anim.defaultClipName != "wall_slide") {
                ecs_datenbank_->animation.setLoop(*player, "wall_slide");
            }
        }

        // Ersten Frame abwarten damit das Animationssystem wall_slide und seinen Sound erkennt
        if (firstPulledFrame) {
            firstPulledFrame = false;
            return;
        }

        glm::vec3 toAnchor = lockedAnchorPos - playerPos;
        float distToAnchor = glm::length(toAnchor);


        float step = hookHead_speed * deltaTime;
        float distToStop = distToAnchor - minDistance;



        if (distToStop <= step) {
            // Nächster Schritt würde minDistance erreichen — sofort triggern bevor
            // wallCollision den Spieler zurückschieben kann
            glm::vec3 pullDir = distToAnchor > 0.01f ? toAnchor / distToAnchor : glm::vec3(0.f, 1.f, 0.f);
            cancel(true);
            hitTarget(pullDir);
            return;
        }

        // distToStop > step → bei vollem Tempo bewegen, kein Overshoot möglich
        glm::vec3 newPlayerPos = playerPos + (toAnchor / distToAnchor) * step;
        ecs_datenbank_->transforms.setWorldPosition(*player, newPlayerPos);
    }
}
void GrapplingHook::cancel(bool resetVelocity) {
    if (!isAbilityActive) return;

    isAbilityActive = false;
    phase = GrapplePhase::HookFlying;
    destroyAttackbox();

    if (ecs_datenbank_ != nullptr) {
        if (ecs_datenbank_->transforms.has(hookHead) && ecs_datenbank_->transforms.has(*player)) {
            ecs_datenbank_->transforms.get(hookHead).position = ecs_datenbank_->transforms.get(*player).position;
        }

        if (resetVelocity && ecs_datenbank_->rigidbodies.has(*player)) {
            ecs_datenbank_->rigidbodies.get(*player).velocity = glm::vec3(0.0f);
        }

        if (ecs_datenbank_->rigidbodies.has(*player)) {
            ecs_datenbank_->rigidbodies.get(*player).useGravity = true;
        }

        if (!ecs_datenbank_->animation.isDeathActive(*player)) {
            input = true;
        }

        if (resetVelocity && ecs_datenbank_->animation.has(*player) && !ecs_datenbank_->animation.isDeathActive(*player)) {
            bool isGrounded = ecs_datenbank_->rigidbodies.has(*player) && ecs_datenbank_->rigidbodies.get(*player).isGrounded;
            ecs_datenbank_->animation.setLoop(*player, isGrounded ? "idle" : "jump_fall");
        }

        // hookHead wieder ausblenden
        hideHookHead();
    }
}

void GrapplingHook::build_render_data(float deltaTime) {
    // Abilities::build_render_data(deltaTime, renderSnapShot);

    if (!isAbilityActive) return;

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



// Prüft mehrere Komponenten für eine Entity kompakt
bool checkEntityComponents(const char* entityName, Entity entity, ecs::EcsDatenbank* ecs) {
    bool ok = true;

    if (!ecs->transforms.has(entity)) {
        std::cout << entityName << " hat keine Transform\n";
        ok = false;
    }
    if (!ecs->rigidbodies.has(entity)) {
        std::cout << entityName << " hat keinen Rigidbody\n";
        ok = false;
    }
    if (!ecs->colliders.existsPhysically(entity)) {
        std::cout << entityName << " hat keinen Collider\n";
        ok = false;
    }
    if (!ecs->mesh_key.existsPhysically(entity)) {
        std::cout << entityName << " hat keinen MeshKey\n";
        ok = false;
    }
    if (!ecs->mesh_handle.existsPhysically(entity)) {
        std::cout << entityName << " hat keinen MeshHandle\n";
        ok = false;
    }

    return ok;
}

void GrapplingHook::showHookHead() {
    if (ecs_datenbank_ == nullptr) return;

    // Nur aktivieren, wenn die Komponente wirklich existiert
    if (ecs_datenbank_->colliders.has(hookHead)) {
        ecs_datenbank_->colliders.setActive(hookHead, true);
    }

    if (ecs_datenbank_->mesh_handle.has(hookHead)) {
        ecs_datenbank_->mesh_handle.setActive(hookHead, true);
    }

    // mesh_key NICHT anfassen, wenn es nicht existiert
    if (ecs_datenbank_->mesh_key.has(hookHead)) {
        ecs_datenbank_->mesh_key.setActive(hookHead, true);
    }

    if (ecs_datenbank_->transforms.has(hookHead)) {
        ecs_datenbank_->transforms.get(hookHead).position = ecs_datenbank_->transforms.get(*player).position;
    }
}

void GrapplingHook::hideHookHead() {
    if (ecs_datenbank_ == nullptr) return;

    // Alles deaktivieren, aber nur wenn vorhanden
    if (ecs_datenbank_->colliders.has(hookHead)) {
        ecs_datenbank_->colliders.setActive(hookHead, false);
    }

    if (ecs_datenbank_->mesh_handle.has(hookHead)) {
        ecs_datenbank_->mesh_handle.setActive(hookHead, false);
    }

    // mesh_key bleibt einfach unangetastet, falls es nie existiert
    // Falls es doch existiert, kannst du es ebenfalls deaktivieren:
    if (ecs_datenbank_->mesh_key.has(hookHead)) {
        ecs_datenbank_->mesh_key.setActive(hookHead, false);
    }
}
