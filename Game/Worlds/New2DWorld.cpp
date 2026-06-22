//
// Created by Konstantin on 23.11.2025.
//

#include "New2DWorld.h"
#include "Resources/audio/audio.h"
#include "Resources/CreateEntity.h"
#include <algorithm>
#include <cassert>
#include <random>

#include "../SimpleTimer.h"
#include "core/Camera.h"
#include "Behavior/BehaviorSystem.h"
#include "Health/HealthSystem.h"

int targetEntity = 0;





New2DWorld::New2DWorld(Window &window)
    : WorldBase_old(window), player(nullptr) {
}

New2DWorld::New2DWorld(Window &window, std::string seed)
    : WorldBase_old(window), player(nullptr) {
    this->seed = seed;
}


New2DWorld::~New2DWorld() {
    if (combatTrackActive && combatSoundtrack != INVALID_SOUND_ID)
        audio::stop_sound(combatSoundtrack);
}

void New2DWorld::setUpWorld() {
    WorldBase_old::setUpWorld();
    reloadCallback = [this](std::string seed) {
    //    clearBehaviorSystemState(); // parentToChildren, childToParent, chase_projektile_timer
        clearHealthSystem();        // activeHits (verhindert stale Timer bei wiederverwendeten Entity-IDs)
        if (onWorldChange) onWorldChange(new New2DWorld(window, seed));
    };

    const bool isFirstLoad = seed.empty() || seed == "none";
    if (isFirstLoad) {
        seed = "assets/objekte/Scene01/Scene01.scene";
        audio::play_sound(audio::load_sound("assets/audio/title_screen.wav"), false);
    }
    CreateEntity::loadScene(seed);
    forceLoad();
    combatSoundtrack = audio::load_sound("assets/audio/drums.mp3");



   // Entity enty = ecs_datenbank.entityManager.createEntity();
   // CreateEntity::loadEntity_Option(enty, "assets/objekte/TestSzene/wall_01.option", glm::vec3(0,-30,0));
   // forceLoad();

    std::vector<Entity> groupEntities = ecs_datenbank.group.entities();
    bool foundPlayer = false;
    for (Entity e : groupEntities) {
        Group group = ecs_datenbank.group.get(e);
        if (group.value == "Target" || group.value == "Enemy") {
            entities.push_back(e);
        }
        if (group.value == "Light") {
            lightShader.addEntity(e);
        }
        if (!foundPlayer && group.value == "Player") {
            foundPlayer = true;
            player = std::make_unique<Player>(ecs_datenbank, e, camera);
            forceLoad(); // loads hookHead mesh created by GrapplingHook
            camera.setFollowEntity(player->player_entity_ptr());
        }
    }
    assert(foundPlayer && "No entity with group 'Player' found in scene");



}
SimpleTimer timer;
void New2DWorld::updateHealthPointEntities() {
    if (timer.isFinished() || !timer.isRunning()) {
        timer.start(6);
        ecs_datenbank.health.resetHealthPointOffsets(); // neue Zufallspositionen generieren
    }
    ecs_datenbank.health.updateHealthPointPositions(ecs_datenbank);
}

void New2DWorld::update(float deltaTime) {
    inputManager.processInput();
    assert(player && "Player not initialized — setUpWorld() must be called first");

    if (!ecs_datenbank.transforms.has(player->player_entity())) {
        if (onWorldChange)
            onWorldChange(new New2DWorld(window, seed));
        return;
    }
    previousPlayerPosition = ecs_datenbank.transforms.get(player->player_entity()).position;



    updateHealthPointEntities();
    updateCombatSoundtrack();
    ecs_datenbank.health.correctHealthPointScales(ecs_datenbank);
    player->update(deltaTime, inputManager);
    changeTarget();

    camera.update(deltaTime, inputManager, ecs_datenbank);

    for (const auto& ability : player->abilities()) {
      //  ability->updateAbility(deltaTime, stagingRenderSnapshot);
    }

    if (inputManager.isKeyPressed(GLFW_KEY_V)) {
        if (onWorldChange) {
            onWorldChange(new New2DWorld(window, seed));
        }
    }
    WorldBase_old::update(deltaTime);

}

void New2DWorld::render(double deltaTime) {
    WorldBase_old::render(deltaTime);

    if (!ecs_datenbank.transforms.has(player->player_entity())) return;
    player->renderPlayer(deltaTime);

}


void New2DWorld::updateCombatSoundtrack() {
    int enemyCount = 0;
    for (Entity e : ecs_datenbank.group.entities()) {
        if (ecs_datenbank.group.get(e).value == "Enemy")
            ++enemyCount;
    }

    bool shouldPlay = enemyCount > 1;
    if (shouldPlay && !combatTrackActive) {
        if (combatSoundtrack != INVALID_SOUND_ID)
            audio::play_sound(combatSoundtrack, true);
        combatTrackActive = true;
    } else if (!shouldPlay && combatTrackActive) {
        if (combatSoundtrack != INVALID_SOUND_ID)
            audio::stop_sound(combatSoundtrack);
        combatTrackActive = false;
    }
}

void New2DWorld::changeTarget() {
    if (entities.size() == 0) return;

    auto deselectTarget = [&](int index) {
        if (index < 0 || index >= (int)entities.size()) return;
        Entity e = entities[index];
        auto it = originalShaders.find(e);
        if (it != originalShaders.end()) {
            ecs_datenbank.shader_key.set(e) = it->second;
            originalShaders.erase(it);
        }
    };

    auto selectTarget = [&](int index) {
        if (index < 0 || index >= (int)entities.size()) return;
        Entity e = entities[index];
        if (originalShaders.find(e) == originalShaders.end())
            originalShaders[e] = ecs_datenbank.shader_key.get(e);
        ecs_datenbank.shader_key.set(e) = ShaderId{ShaderType::GLOWING_2D_SHADER};
    };

    glm::vec3 direction = glm::vec3(inputManager.getLeftStickDirection() * range, 0);
    if (glm::length(direction) == 0.0f) {
        deselectTarget(targetEntity);
        targetEntity = -1;
        return;
    }

    glm::vec3 origin   = ecs_datenbank.transforms.get(player->player_entity()).position;
    glm::vec3 dirNorm  = glm::normalize(direction);

    int   bestIndex = -1;
    float bestDist  = std::numeric_limits<float>::max();

    // Tote Entities aus der Liste entfernen
    entities.erase(std::remove_if(entities.begin(), entities.end(),
        [this](Entity e){ return !ecs_datenbank.transforms.has(e); }), entities.end());
    if (entities.empty()) return;

    for (int i = 0; i < (int)entities.size(); ++i) {
        glm::vec3 position = ecs_datenbank.transforms.getWorldTransformation(entities[i]).position;
        glm::vec3 toEntity = position - origin;

        float dist = glm::length(toEntity);
        if (dist == 0.0f) continue;

        float angle = std::acos(glm::clamp(glm::dot(glm::normalize(toEntity), dirNorm), -1.0f, 1.0f));
        if (angle > maxAngle) continue;

        if (dist < bestDist) {
            bestDist  = dist;
            bestIndex = i;
        }
    }

    if (bestIndex < 0) return;
    if (bestIndex != targetEntity) {
        deselectTarget(targetEntity);
        targetEntity = bestIndex;
        selectTarget(targetEntity);
    }

    if (inputManager.inputTriggered(GLFW_KEY_LEFT, GLFW_GAMEPAD_BUTTON_DPAD_LEFT)) {
        deselectTarget(targetEntity);
        targetEntity--;
        if (targetEntity < 0) targetEntity = entities.size() - 1;
        selectTarget(targetEntity);
    }
    if (inputManager.inputTriggered(GLFW_KEY_RIGHT, GLFW_GAMEPAD_BUTTON_DPAD_RIGHT)) {
        deselectTarget(targetEntity);
        targetEntity++;
        if (targetEntity >= (int)entities.size()) targetEntity = 0;
        selectTarget(targetEntity);
    }

    player->set_taget_entiy(entities[targetEntity]);
}
