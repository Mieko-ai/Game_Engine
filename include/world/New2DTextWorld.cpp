//
// Created by Konstantin on 23.11.2025.
//

#include "New2DTextWorld.h"

#include <random>

#include "core/Camera.h"
#include "core/CollisionStep.h"
#include "ecs/Systems/PhysiksSystem.h"


Entity dirt;




int targetEntity = 0;


GpuLoadRequest gpu;

GpuWorldUpdate gpuUpdate;

static glm::vec2 randomPositionAround(const glm::vec2 &center, float radius) {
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



New2DTextWorld::New2DTextWorld(Ecs_Datenbank &world, Loaderloop &loader, Window *window) : WorldBase(
        world, loader, window), player(world, glm::vec3(0)) {
    Entity_Loader enty_loader;
    LoadRequest req;


    camera.setFollowEntity(player.player_entity_ptr());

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
        CreateEntity::configureEntityandCreate(newObj,
            ecs_datenbank,
            "assets/objekte/smily.style",
            pos,
            Rigidbody::Static(),
            Collider {LAYER_ENTITY, LAYER_PLAYER|LAYER_PROJECTILE|LAYER_ENTITY, ColliderType::Hitbox},
            Box{glm::vec3(4), glm::vec3(0, 0, 0)}
        );
        std::cout << "Smily: " << newObj << "\n";

        entities.push_back(newObj);
    }

    Entity e = entities[0];
    world.shader_key.set(e) = ShaderId{ShaderType::GLOWING_2D_SHADER};

    {

        auto newObj = world.entityManager.createEntity();
        CreateEntity::configureEntityandCreate(newObj,
            ecs_datenbank,
            "assets/objekte/dirt.style",
            glm::vec3(0, -20, 0),
            Rigidbody::Static(),
            Collider {LAYER_WALL, LAYER_PLAYER|LAYER_PROJECTILE|LAYER_ENTITY, ColliderType::Solid},
            Box{glm::vec3(5), glm::vec3(0, 0, 0)}
        );
        std::cout << "Dirt: " << newObj << "\n";

    }
    {

        auto newObj = world.entityManager.createEntity();
        CreateEntity::configureEntityandCreate(newObj, ecs_datenbank, "assets/objekte/dirt.style", glm::vec3(5, -15, 0),
            Rigidbody::Static(),
            Collider {LAYER_WALL, LAYER_PLAYER|LAYER_PROJECTILE|LAYER_ENTITY, ColliderType::Solid},
            Box{glm::vec3(5), glm::vec3(0, 0, 0)}
        );
        std::cout << "Dirt: " << newObj << "\n";
    }


    player.set_taget_entiy(entities[0]);
}

void New2DTextWorld::update(float deltaTime) {
    auto worldWriteLock = ecs_datenbank.lockForWrite();
    previousPlayerPosition = ecs_datenbank.transforms.get(player.player_entity()).position;
    //  simulate(world, deltaTime);


    player.update(deltaTime, inputManager);
    changeTarget();

    camera.update(deltaTime, inputManager, ecs_datenbank);

    simulateGravity(ecs_datenbank, deltaTime);

    collisionEvents(ecs_datenbank, deltaTime);
    wallCollision(ecs_datenbank);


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


