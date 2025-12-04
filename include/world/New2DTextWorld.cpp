//
// Created by Konstantin on 23.11.2025.
//

#include "New2DTextWorld.h"

#include <random>

#include "PhysicsStep.h"
#include "core/Camera.h"
#include "core/Camera.h"

struct GrappleState {
    bool isGrappleActive = false;
    glm::vec3 grappleVel = glm::vec3(0.0f);
    glm::vec3 grapplePos = glm::vec3(0.0f);
};

GrappleState playerGrapple;

Entity dirt;


float restLength = 5; // beim Aufprall gespeichert
float stiffness = 80.0f; // wie stark die Feder zieht (Hook Stärke)
float dampingFactor = 8.0f; // wie stark “Geschwindigkeit entlang des Seils” gedämpft wird

bool input = true;

int grabbleEntity = 0;


New2DTextWorld::New2DTextWorld(Ecs_Datenbank &world, Loaderloop &loader, Window *window) : WorldBase(
    world, loader, window) {
    glm::vec3 pos = glm::vec3(0, 0, 0);

    //SPieler
    auto newPlayer = world.entityManager.createEntity();
    LoadRequest req;
    req.position = pos;
    req.entityId = newPlayer;
    req.path = "assets/objekte/player.style";

    Entity_Loader enty_loader;
    GpuLoadRequest gpu = enty_loader.loadEntity(req, world);
    GpuWorldUpdate gpuUpdate = enty_loader.loadGpuEntity(gpu);
    enty_loader.applyGpuUpdate(gpuUpdate, world);

    player = newPlayer;
    world.rigidbodies.insert(player, Rigidbody::Static());
  //  world.rigidbodies.set(player).mass = 10.0f;
    world.animation_states.insert_or_assign(newPlayer, AnimationStateComponent{"idle", 0});
    world.colors.insert(newPlayer, Color{glm::vec4(1.0f, .0f, .0f, 1.0f)});

    //Fünf objs
    for (int i = 0; i < 5; ++i) {
        glm::vec3 pos = glm::vec3(0);
        int attempts = 0;
        const int maxAttempts = 50; // Safety-Net

        while (pos.y <= 0.0f && attempts < maxAttempts) {
            glm::vec2 randPos = randomPositionAround(glm::vec3(0, 30, 0), 30.0f);
            pos = glm::vec3(randPos.x, randPos.y, 0.f);
            attempts++;
        }

        auto newObj = world.entityManager.createEntity();
        LoadRequest req;
        req.position = pos;
        req.entityId = newObj;
        req.path = "assets/objekte/smily.style";

        GpuLoadRequest gpu = enty_loader.loadEntity(req, world);
        GpuWorldUpdate gpuUpdate = enty_loader.loadGpuEntity(gpu);
        enty_loader.applyGpuUpdate(gpuUpdate, world);

        world.rigidbodies.insert_or_assign(newObj, Rigidbody::Static());
        world.animation_states.insert_or_assign(newObj, AnimationStateComponent{"idle", 0});
        world.colors.insert(newObj, Color{glm::vec4(1.0f, .0f, .0f, 1.0f)});

        entities.push_back(newObj);
    }

    Entity e = entities[0];
    world.shader_key.set(e) = ShaderId{ShaderType::GLOWING_2D_SHADER};

    // Dirt für collider test
    pos = glm::vec3(0);
    int attempts = 0;
    const int maxAttempts = 50; // Safety-Net

    while (pos.y <= 0.0f && attempts < maxAttempts) {
        glm::vec2 randPos = randomPositionAround(glm::vec3(0, 30, 0), 30.0f);
        pos = glm::vec3(randPos.x, randPos.y, 0.f);
        attempts++;
    }

    auto newObj = world.entityManager.createEntity();
    req;
    req.position = pos;
    req.entityId = newObj;
    req.path = "assets/objekte/dirt.style";

    gpu = enty_loader.loadEntity(req, world);
    gpuUpdate = enty_loader.loadGpuEntity(gpu);
    enty_loader.applyGpuUpdate(gpuUpdate, world);

    world.rigidbodies.insert_or_assign(newObj, Rigidbody::Static());
    world.animation_states.insert_or_assign(newObj, AnimationStateComponent{"idle", 0});
    world.colors.insert(newObj, Color{glm::vec4(1.0f, .0f, .0f, 1.0f)});

    // dirt als platform:

    pos = glm::vec3(0);

    newObj = world.entityManager.createEntity();
    req;
    req.position = pos;
    req.entityId = newObj;
    req.path = "assets/objekte/dirt.style";

    gpu = enty_loader.loadEntity(req, world);
    gpuUpdate = enty_loader.loadGpuEntity(gpu);
    enty_loader.applyGpuUpdate(gpuUpdate, world);

    world.rigidbodies.insert_or_assign(newObj, Rigidbody::Static());
    world.animation_states.insert_or_assign(newObj, AnimationStateComponent{"idle", 0});
    world.colors.insert(newObj, Color{glm::vec4(1.0f, .0f, .0f, 1.0f)});
    world.transforms.set(newObj).scale = glm::vec3(6.0f);
    dirt = newObj;
}

void New2DTextWorld::update(float deltaTime) {
    auto worldWriteLock = world.lockForWrite();
    previousPlayerPosition = world.transforms.get(player).position;
    //  simulate(world, deltaTime);
    //   world.transforms.get(player).position += playerGrapple.grappleVel * deltaTime;

    //  DistanzConstraint();
    playerMovement(deltaTime);
    if (input) {
        simulatePysiks(world, deltaTime);
    }
    checkCollisionHere();
    worldWriteLock.unlock();
    WorldBase::update(deltaTime);
}

void New2DTextWorld::playerMovement(float deltatime) {
    //PLayerMovements

    auto &transform = world.transforms.get(player);
    auto &rigidbody = world.rigidbodies.get(player);
    // Kollision Boden


    // Bodenhöhe in deinem Spiel (kann später collider-basierend sein)
    const float groundLevel = 0.0f;


    if (inputManager.isKeyPressed(GLFW_KEY_RIGHT_SHIFT)) {
        rigidbody.velocity.y = 40.0f;
    }

    if (inputManager.isKeyPressed(GLFW_KEY_K)) {
        Entity anchorEntity = entities[grabbleEntity];

        glm::vec3 playerPosition = world.transforms.get(player).position;
        glm::vec3 anchorPosition = world.transforms.get(anchorEntity).position;

        playerGrapple.grapplePos = anchorPosition;
        playerGrapple.isGrappleActive = true;
        isPLayerAttached = true;

        rigidbody.velocity = glm::vec3(0.0f);
        input = false;
        restLength = glm::length(anchorPosition - playerPosition); // Seillänge beim Schuss
    }


    if (inputManager.isKeyPressed(GLFW_KEY_LEFT)) {
        world.shader_key.set(entities[grabbleEntity]) = ShaderId{ShaderType::ENTITY_SHADER};
        grabbleEntity--;
        if (grabbleEntity < 0) grabbleEntity = entities.size() - 1;
        world.shader_key.set(entities[grabbleEntity]) = ShaderId{ShaderType::GLOWING_2D_SHADER};
    }
    if (inputManager.isKeyPressed(GLFW_KEY_RIGHT)) {
        world.shader_key.set(entities[grabbleEntity]) = ShaderId{ShaderType::ENTITY_SHADER};
        grabbleEntity++;
        if (grabbleEntity >= entities.size()) grabbleEntity = 0;
        world.shader_key.set(entities[grabbleEntity]) = ShaderId{ShaderType::GLOWING_2D_SHADER};
    }
    if (isPLayerAttached) {
        printf("Spielerposition: %f %f %f\n", transform.position.x, transform.position.y, transform.position.z);
        grappleLogic();
    }
    //   updateGrapple(deltatime);
    float speed = 0.5f;


    glm::vec2 movementDirection = inputManager.getDirectionalInput();


    if (rigidbody.isGrounded) {
        if (inputManager.inputJumpTriggered() && input) {
            std::cout << "Entity:" << player << " is grounded" << std::endl;
            rigidbody.velocity.y += 150.0f;
        }
    }

    if (inputManager.inputSprintTriggered() && input) {
        speed = 1.0f;
    }
    // kleine Toleranz, damit Floating-Point-Mist nicht nervt
    float epsilon = 0.3f;

    bool hasX = std::abs(movementDirection.x) > epsilon;
    bool hasY = std::abs(movementDirection.y) > epsilon;

    // Nur reagieren, wenn NUR horizontale Bewegung (kein diagonales Input)
    if (hasX && !hasY) {
        // Rechtsbewegung → sprite nach rechts schauen lassen
        if (movementDirection.x > 0.0f) {
            transform.scale.x = std::abs(transform.scale.x);
        }
        // Linkebewegung → sprite spiegeln
        else {
            transform.scale.x = -std::abs(transform.scale.x);
        }
    }
    if (input) {
        world.transforms.get(player).position += glm::vec3(movementDirection.x, 0, 0) * speed;
    }
}


glm::vec2 New2DTextWorld::randomPositionAround(const glm::vec2 &center, float radius) {
    static std::mt19937 rng(std::random_device{}()); // einmal initialisieren
    std::uniform_real_distribution<float> angleDist(0.0f, 2.0f * M_PI);
    std::uniform_real_distribution<float> radiusDist(0.0f, radius);

    float angle = angleDist(rng);
    float r = radiusDist(rng);

    return glm::vec2{
        center.x + std::cos(angle) * r,
        center.y + std::sin(angle) * r
    };
}

// https://chatgpt.com/share/692b68ed-625c-800a-9cc8-393af0929d87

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


void New2DTextWorld::checkCollisionHere() {
    Transformation &transform = world.transforms.get(player);
    Rigidbody *rigidbody = world.rigidbodies.try_get(player, "player rigidbody");
    Collider *playerCollider = world.colliders.try_get(player, "player collider");

    if (!playerCollider) {
        return;
    }

    auto collidesAt = [&](const glm::vec3 &position) {
        return isColliderCollidingWithWorldAtPosition(position, *playerCollider, world, player);
    };

    glm::vec3 correctedPosition = transform.position;
    bool hasCollision = collidesAt(correctedPosition);

    if (hasCollision) {
        // Versuche, die jeweilige Achse zurückzunehmen, um eine einfache Trennung zu erreichen.
        glm::vec3 yResolved = glm::vec3(correctedPosition.x, previousPlayerPosition.y, correctedPosition.z);
        if (!collidesAt(yResolved)) {
            correctedPosition.y = previousPlayerPosition.y;
            if (rigidbody) {
                if (rigidbody->velocity.y < 0.0f) {
                    rigidbody->isGrounded = true;
                }
                rigidbody->velocity.y = 0.0f;
            }
            hasCollision = collidesAt(correctedPosition);
        }

        if (hasCollision) {
            glm::vec3 xResolved = glm::vec3(previousPlayerPosition.x, correctedPosition.y, correctedPosition.z);
            if (!collidesAt(xResolved)) {
                correctedPosition.x = previousPlayerPosition.x;
                if (rigidbody) {
                    rigidbody->velocity.x = 0.0f;
                }
                hasCollision = collidesAt(correctedPosition);
            }
        }

        if (hasCollision) {
            correctedPosition = previousPlayerPosition;
            if (rigidbody) {
                rigidbody->velocity = glm::vec3(0.0f);
            }
        }
    }

    transform.position = correctedPosition;

    // Bodencheck: kleine Abfrage nach unten, ob wir stabil stehen
    if (rigidbody && !rigidbody->isGrounded) {
        glm::vec3 groundedTest = correctedPosition;
        groundedTest.y -= 0.1f;
        if (collidesAt(groundedTest)) {
            rigidbody->isGrounded = true;
            rigidbody->velocity.y = 0.0f;
        }
    }
}

void New2DTextWorld::grappleLogic() {
    float distance = glm::distance(playerGrapple.grapplePos, world.transforms.get(player).position);

    glm::vec3 dir = (playerGrapple.grapplePos - world.transforms.get(player).position);

    glm::vec3 normalizedDir = glm::normalize(dir);
    if (distance > 5.0f) {
        playerGrapple.grappleVel = normalizedDir * 150.0f;
    } else {
        playerGrapple.grappleVel = glm::vec3(0.0f);
        world.rigidbodies.get(player).velocity = glm::vec3(0.0f);
        isPLayerAttached = false;
        input = true;
    }
}

bool New2DTextWorld::isColliderCollidingWithWorldAtPosition(
    const glm::vec3 &testPositionColliderOwner,
    const Collider &selfCollider,
    Ecs_Datenbank &world,
    ecs::Entity selfEntityId
) {
    // Alle Entities, die einen Collider haben
    std::vector<Entity> entitiesWithCollider = world.colliders.entities();

    for (Entity otherEntityId: entitiesWithCollider) {
        // Sich selbst ignorieren
        if (otherEntityId == selfEntityId) {
            continue;
        }

        const Collider *otherCollider = world.colliders.try_get(otherEntityId, "col");
        if (!otherCollider) {
            continue;
        }

        const ecs::Transformation *otherTransform = world.transforms.try_get(otherEntityId, "trans");
        if (!otherTransform) {
            continue;
        }

        glm::vec3 otherWorldPosition = otherTransform->position;

        // Hier nutzen wir direkt deine zentrale Kollisionsfunktion
        if (ColliderLogic::checkCollision(testPositionColliderOwner, selfCollider,
                                          otherWorldPosition, *otherCollider)) {
            return true;
        }
    }

    return false;
}
