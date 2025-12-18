//
// Created by Konstantin on 23.11.2025.
//

#include "New2DTextWorld.h"

#include <random>

#include "PhysicsStep.h"
#include "core/Camera.h"
#include "core/CollisionStep.h"
#include "ecs/Systems/Physiks.h"


Entity dirt;




int targetEntity = 0;


GpuLoadRequest gpu;

GpuWorldUpdate gpuUpdate;



New2DTextWorld::New2DTextWorld(Ecs_Datenbank &world, Loaderloop &loader, Window *window) : WorldBase(
        world, loader, window), player(world, glm::vec3(0)) {
    Entity_Loader enty_loader;
    LoadRequest req;


    glm::vec3 pos = glm::vec3(0, -20, 0);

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
        world.colliders.remove(newObj);

        entities.push_back(newObj);
    }

    Entity e = entities[0];
    world.shader_key.set(e) = ShaderId{ShaderType::GLOWING_2D_SHADER};

    // Dirt für collider test
    int attempts = 0;
    const int maxAttempts = 50; // Safety-Net

    while (pos.y <= 0.0f && attempts < maxAttempts) {
        glm::vec2 randPos = randomPositionAround(glm::vec3(0, 30, 0), 30.0f);
        pos = glm::vec3(randPos.x, randPos.y, 0.f);
        attempts++;
    }
    {

    pos = glm::vec3(0, -20, 0);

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
    world.colors.insert(newObj, Color{glm::vec4(1.0f, 1.0f, 1.0f, 1.0f)});
    world.shader_key.insert_or_assign(newObj, ShaderId{ShaderType::GLOWING_2D_SHADER});

    world.colliders.remove(newObj);
    Collider collider;
    auto scale = ecs_datenbank.transforms.get(newObj).scale;
    scale.z = scale.x;
    collider.boxes.push_back(Box{scale, glm::vec3(0)});
    collider.colliderType = ColliderType::Solid;
    collider.layer = LAYER_WALL;
    collider.mask = LAYER_PLAYER | LAYER_PROJECTILE | LAYER_ENEMY;

    world.colliders.insert_or_assign(newObj, collider);

    std::cout << "Dirt: " << newObj << "\n";
    }
    {

        pos = glm::vec3(5, -15, 0);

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
        world.colors.insert(newObj, Color{glm::vec4(1.0f, 1.0f, 1.0f, 1.0f)});
        world.shader_key.insert_or_assign(newObj, ShaderId{ShaderType::GLOWING_2D_SHADER});

        world.colliders.remove(newObj);
        Collider collider;
        auto scale = ecs_datenbank.transforms.get(newObj).scale;
        scale.z = scale.x;
        collider.boxes.push_back(Box{scale, glm::vec3(0)});
        collider.colliderType = ColliderType::Solid;
        collider.layer = LAYER_WALL;
        collider.mask = LAYER_PLAYER | LAYER_PROJECTILE | LAYER_ENEMY;

        world.colliders.insert_or_assign(newObj, collider);

        std::cout << "Dirt: " << newObj << "\n";
    }
    // dirt als platform:
    /*
        pos = glm::vec3(-20,-30,0);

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
        */

    player.set_taget_entiy(entities[0]);
}

void New2DTextWorld::update(float deltaTime) {
    auto worldWriteLock = ecs_datenbank.lockForWrite();
    previousPlayerPosition = ecs_datenbank.transforms.get(player.player_entity()).position;
    //  simulate(world, deltaTime);


    player.update(deltaTime, inputManager);
    changeTarget();

    collisionSystem(ecs_datenbank, deltaTime);
    esc::physiks(ecs_datenbank);
    simulateGravity(ecs_datenbank, deltaTime);
    worldWriteLock.unlock();
    WorldBase::update(deltaTime);
}



void New2DTextWorld::changeTarget() {
    if (inputManager.inputTriggered(GLFW_KEY_LEFT, GLFW_GAMEPAD_BUTTON_DPAD_LEFT)) {
        ecs_datenbank.shader_key.set(entities[targetEntity]) = ShaderId{ShaderType::ENTITY_SHADER};
        targetEntity--;
        if (targetEntity < 0) targetEntity = entities.size() - 1;
        ecs_datenbank.shader_key.set(entities[targetEntity]) = ShaderId{ShaderType::GLOWING_2D_SHADER};
    }
    if (inputManager.inputTriggered(GLFW_KEY_RIGHT, GLFW_GAMEPAD_BUTTON_DPAD_RIGHT)) {
        ecs_datenbank.shader_key.set(entities[targetEntity]) = ShaderId{ShaderType::ENTITY_SHADER};
        targetEntity++;
        if (targetEntity >= entities.size()) targetEntity = 0;
        ecs_datenbank.shader_key.set(entities[targetEntity]) = ShaderId{ShaderType::GLOWING_2D_SHADER};
    }

    player.set_taget_entiy(entities[targetEntity]);
}


// https://chatgpt.com/share/692b68ed-625c-800a-9cc8-393af0929d87



/*
void New2DTextWorld::checkCollisionHere() {
    Transformation &transform = world.transforms.get(player);
    Rigidbody *rigidbody = world.rigidbodies.try_get(player, "player rigidbody");
    Collider *playerCollider = world.colliders.try_get(player, "player collider");

    if (!playerCollider) {
        return;
    }
    auto collidesAt = [&](const glm::vec3 &position) {
        return isColliderCollidingWithWorldAtPosition(position, *playerCollider, world, player.player_entity());
    };

    glm::vec3 correctedPosition = transform.position;
    bool hasCollision = collidesAt(correctedPosition);

    rigidbody->isGrounded = false;
    if (hasCollision) {
        // Versuche, die jeweilige Achse zurückzunehmen, um eine einfache Trennung zu erreichen.

        //boden
        glm::vec3 yResolved = glm::vec3(correctedPosition.x, previousPlayerPosition.y, correctedPosition.z);
        if (!collidesAt(yResolved)) {
            correctedPosition.y = previousPlayerPosition.y;
            if (rigidbody) {
                rigidbody->velocity.y = 0.0f;
                if (rigidbody->velocity.y < 0.0f) {
                    rigidbody->isGrounded = true;
                }
            }
            hasCollision = collidesAt(correctedPosition);
        }

        //Wand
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


*/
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
