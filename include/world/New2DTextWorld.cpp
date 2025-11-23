//
// Created by Konstantin on 23.11.2025.
//

#include "New2DTextWorld.h"

#include <random>

#include "PhysicsStep.h"

New2DTextWorld::New2DTextWorld(World_Entities &world, Loaderloop &loader, Window *window) : WorldBase(
    world, loader, window) {
    glm::vec3 pos = glm::vec3(0, 30, 0);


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
    world.rigidbodies.insert_or_assign(newPlayer, Rigidbody::Dynamic());
    world.rigidbodies.set(player).mass = 10.0f;
    world.animation_states.insert_or_assign(newPlayer, AnimationStateComponent{"idle", 0});
    world.colors.insert(newPlayer, Color{glm::vec4(1.0f, .0f, .0f, 1.0f)});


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

        Entity_Loader loader;
        GpuLoadRequest gpu = loader.loadEntity(req, world);
        GpuWorldUpdate gpuUpdate = loader.loadGpuEntity(gpu);
        loader.applyGpuUpdate(gpuUpdate, world);

        world.rigidbodies.insert_or_assign(newObj, Rigidbody::Static());
        world.animation_states.insert_or_assign(newObj, AnimationStateComponent{"idle", 0});
        world.colors.insert(newObj, Color{glm::vec4(1.0f, .0f, .0f, 1.0f)});
    }
}

void New2DTextWorld::update(float deltaTime) {
    auto worldWriteLock = world.lockForWrite();
    simulate(world, deltaTime);

    playerMovement();

    worldWriteLock.unlock();
    WorldBase::update(deltaTime);
}

void New2DTextWorld::playerMovement() {
    //PLayerMovements

    auto &transform = world.transforms.get(player);
    auto &rigidbody = world.rigidbodies.get(player);
    // Kollision Boden
    bool isGrounded = false;


    // Bodenhöhe in deinem Spiel (kann später collider-basierend sein)
    const float groundLevel = 0.0f;


    // Kollision Boden
    if (Collider *collider = world.colliders.try_get(player, "4")) {
        const glm::vec3 scale = transform.scale; // oder (trans ? trans->scale : glm::vec3(1))
        const ShapeKey &shape = collider->shape;
        const glm::vec3 halfExt = shapeHalfExtents(shape, scale);

        const float bottom = (transform.position + collider->localOffset).y - halfExt.y;
        if (bottom <= 0.f) {
            isGrounded = true;
        }
    }


    if (inputManager.isKeyPressed(GLFW_KEY_RIGHT_SHIFT)) {
        world.addForce(player, glm::vec3(.0f, 2000.0f, 0.0f));
    }
    float speed = 0.5f;


    glm::vec2 movementDirection = inputManager.getDirectionalInput();


    if (isGrounded) {
        if (inputManager.isKeyPressed(static_cast<int>(key::JUMP))) {
            world.addForce(player, glm::vec3(.0f, 2000.0f, 0.0f));
        }
        if (inputManager.isKeyHeld(static_cast<int>(key::SPRINT))) {
            speed = 1.0f;
        }
    }
    // kleine Toleranz, damit Floating-Point-Mist nicht nervt
    const float epsilon = 0.001f;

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

    world.transforms.get(player).position += glm::vec3(movementDirection.x, 0, 0) * speed;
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
