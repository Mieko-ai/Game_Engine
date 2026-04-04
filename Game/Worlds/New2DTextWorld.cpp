//
// Created by Konstantin on 23.11.2025.
//

#include "New2DTextWorld.h"

#include <cassert>
#include <random>

#include "../SimpleTimer.h"
#include "core/Camera.h"


Entity dirt;


int targetEntity = 0;


GpuLoadRequest gpu;

GpuWorldUpdate gpuUpdate;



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
            player = std::make_unique<Player>(ecs_datenbank, e, camera, *this);
            ecs_datenbank.health.setHealth(player->player_entity(), 3, ecs_datenbank);
            camera.setFollowEntity(player->player_entity_ptr());
        }
    }
    assert(foundPlayer && "No entity with group 'Player' found in scene");


}
SimpleTimer timer;
void New2DTextWorld::updateHealthPointEntities() {
    if (timer.isFinished() || !timer.isRunning()) {
        timer.start(6);
        ecs_datenbank.health.resetHealthPointOffsets(); // neue Zufallspositionen generieren
    }
    ecs_datenbank.health.updateHealthPointPositions(ecs_datenbank);
}

void New2DTextWorld::update(float deltaTime) {
    assert(player && "Player not initialized — setUpWorld() must be called first");
    previousPlayerPosition = ecs_datenbank.transforms.get(player->player_entity()).position;


    updateHealthPointEntities();
    ecs_datenbank.health.correctHealthPointScales(ecs_datenbank);
    player->update(deltaTime, inputManager);
    changeTarget();

    camera.update(deltaTime, inputManager, ecs_datenbank);

    for (const auto& ability : player->abilities()) {
        ability->updateAbility(deltaTime, stagingRenderSnapshot);
    }

    if (inputManager.isKeyPressed(GLFW_KEY_V)) {
        if (onWorldChange) {
            onWorldChange(new New2DTextWorld(window));
        }

    }
    WorldBase::update(deltaTime);

}

void New2DTextWorld::render(double deltaTime) {
    WorldBase::render(deltaTime);

    player->renderPlayer(deltaTime);

}


void New2DTextWorld::changeTarget() {
    if (entities.size() == 0) return;

    glm::vec3 direction = glm::vec3(inputManager.getLeftStickDirection() * range, 0);
    if (glm::length(direction) == 0.0f) {
        if (targetEntity >= 0 && targetEntity < (int)entities.size()) {
            ecs_datenbank.shader_key.set(entities[targetEntity]) = ShaderId{ShaderType::ENTITY_SHADER};
        }
        targetEntity = -1;
        return;
    }

    glm::vec3 origin   = ecs_datenbank.transforms.get(player->player_entity()).position;
    glm::vec3 dirNorm  = glm::normalize(direction);

    int   bestIndex = -1;
    float bestPerp  = std::numeric_limits<float>::max();

    for (int i = 0; i < (int)entities.size(); ++i) {
        glm::vec3 position = ecs_datenbank.transforms.getWorldTransformation(entities[i]).position;
        glm::vec3 toEntity = position - origin;

        float along = glm::dot(toEntity, dirNorm);
        if (along <= 0.0f) continue; // hinter dem Spieler → ignorieren

        float perp = glm::length(toEntity - along * dirNorm);
        if (perp < bestPerp) {
            bestPerp  = perp;
            bestIndex = i;
        }
    }

    if (bestIndex < 0) return;
    if (targetEntity >= 0 && targetEntity < (int)entities.size()) {
        ecs_datenbank.shader_key.set(entities[targetEntity]) = ShaderId{ShaderType::ENTITY_SHADER};
    }
    targetEntity = bestIndex;
    ecs_datenbank.shader_key.set(entities[targetEntity]) = ShaderId{ShaderType::GLOWING_2D_SHADER};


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
