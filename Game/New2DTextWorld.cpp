//
// Created by Konstantin on 23.11.2025.
//

#include "New2DTextWorld.h"

#include <cassert>
#include <random>

#include "core/Camera.h"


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


New2DTextWorld::New2DTextWorld(Window &window)
    : WorldBase(window), player(nullptr) {
}


void New2DTextWorld::setUpWorld() {
    WorldBase::setUpWorld();
/*
    for (int i = 0; i < 5; ++i) {
        glm::vec3 pos = glm::vec3(0);
        int attempts = 0;
        const int maxAttempts = 50; // Safety-Net

        while (pos.y <= 0.0f && attempts < maxAttempts) {
            glm::vec2 randPos = randomPositionAround(glm::vec3(0, 30, 0), 30.0f);
            pos = glm::vec3(randPos.x, randPos.y, 0.f);
            attempts++;
        }

        auto newObj = ecs_datenbank.entityManager.createEntity();
        /*    CreateEntity::loadEntity_Option(newObj,
                                                   ecs_datenbank,
                                                   "assets/objekte/smily.style",
                                                   pos,
                                                   Rigidbody::Static(),
                                                   CollisionBody{
                                                       LAYER_ENTITY, LAYER_PLAYER | LAYER_PROJECTILE | LAYER_ENTITY,
                                                       ColliderType::Hitbox
                                                   },
                                                   Sphere{2, glm::vec3(0)}
            );
        CreateEntity::loadEntity_Option(newObj, "assets/objekte/smily.option", pos);
        forceLoad();
        std::cout << "Smily: " << newObj << "\n";

        entities.push_back(newObj);
    }

    Entity e = entities[0];
    ecs_datenbank.transforms.get(e).scale = glm::vec3(1);
    //  ecs_datenbank.parents.insert(e, {player.player_entity()});

    ecs_datenbank.shader_key.set(e) = ShaderId{ShaderType::GLOWING_2D_SHADER};
    {
        auto newObj = ecs_datenbank.entityManager.createEntity();
        /*       CreateEntity::loadEntity_Option(newObj,
                                                      ecs_datenbank,
                                                      "assets/objekte/dirt.style",
                                                      glm::vec3(0, -20, 0),
                                                      Rigidbody::Static(),
                                                      CollisionBody{
                                                          LAYER_WALL, LAYER_PLAYER | LAYER_PROJECTILE | LAYER_ENTITY,
                                                          ColliderType::Solid
                                                      },
                                                      Box{glm::vec3(5), glm::vec3(0, 0, 0)}
               );
        CreateEntity::loadEntity_Option(newObj, "assets/objekte/dirt.option", glm::vec3(0));
        forceLoad();

        std::cout << "Dirt: " << newObj << "\n";
    }
    {
        auto newObj = ecs_datenbank.entityManager.createEntity();
        /*   CreateEntity::loadEntity_Option(newObj, ecs_datenbank, "assets/objekte/dirt.style", glm::vec3(5, -15, 0),
                                                  Rigidbody::Static(),
                                                  CollisionBody{
                                                      LAYER_WALL, LAYER_PLAYER | LAYER_PROJECTILE | LAYER_ENTITY,
                                                      ColliderType::Solid
                                                  },
                                                  Box{glm::vec3(5), glm::vec3(0, 0, 0)}
           );


        CreateEntity::loadEntity_Option(newObj, "assets/objekte/dirt.option", glm::vec3(0));
        forceLoad();

        std::cout << "Dirt: " << newObj << "\n";
    }




    player.set_taget_entiy(entities[0]);
*/
  /*  ResourceLoader loader;
    SceneResources scene = loader.loadSzenen("assets/objekte/Level_01.scene");

    std::cout << "Scene: " << scene.sceneName << "\n";
    std::cout << "Gravity: " << scene.gravity.y << "\n";
    std::cout << "Entity Count: " << scene.entities.size() << "\n";
*/
    CreateEntity::loadScene("assets/objekte/test_world/First_Test_World.scene");
    forceLoad();



   // Entity enty = ecs_datenbank.entityManager.createEntity();
   // CreateEntity::loadEntity_Option(enty, "assets/objekte/TestSzene/wall_01.option", glm::vec3(0,-30,0));
   // forceLoad();

    std::vector<Entity> groupEntities = ecs_datenbank.group.entities();
    bool foundPlayer = false;
    for (Entity e : groupEntities) {
        Group group = ecs_datenbank.group.get(e);
        if (group.value == "Target") {
            entities.push_back(e);
        }
        if (!foundPlayer && group.value == "Player") {
            foundPlayer = true;
            player = std::make_unique<Player>(ecs_datenbank, e, camera);
            camera.setFollowEntity(player->player_entity_ptr());
        }
    }
    assert(foundPlayer && "No entity with group 'Player' found in scene");


}

void New2DTextWorld::update(float deltaTime) {
    assert(player && "Player not initialized — setUpWorld() must be called first");
    previousPlayerPosition = ecs_datenbank.transforms.get(player->player_entity()).position;


    player->update(deltaTime, inputManager);
    changeTarget();

    camera.update(deltaTime, inputManager, ecs_datenbank);

    for (const auto& ability : player->abilities()) {
        ability->updateAbility(deltaTime, stagingRenderSnapshot);
    }

    WorldBase::update(deltaTime);
}

void New2DTextWorld::render(double deltaTime) {
    WorldBase::render(deltaTime);

    player->renderPlayer(deltaTime);

}


void New2DTextWorld::changeTarget() {
    if (entities.size() == 0) return;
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

    player->set_taget_entiy(entities[targetEntity]);
}
