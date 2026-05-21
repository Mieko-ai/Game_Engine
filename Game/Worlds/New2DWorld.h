//
// Created by Konstantin on 23.11.2025.
//

#ifndef GAME_ENVIROMENT_NEW2DTEXTWORLD_H
#define GAME_ENVIROMENT_NEW2DTEXTWORLD_H
#include <memory>
#include <unordered_map>
#include <world/WorldBase_old.h>
#include "Resources/audio/audio.h"
#include "../Player.h"


class New2DWorld : public WorldBase_old{
public:
    New2DWorld(Window &window);

    New2DWorld(Window &window, std::string seed);

    ~New2DWorld() override;
    void setUpWorld() override;

    void updateHealthPointEntities();

    void update(float deltaTime) override;
    void render(double deltaTime) override;
private:
    void changeTarget();
    void updateCombatSoundtrack();

    SoundID combatSoundtrack = INVALID_SOUND_ID; // TODO: in setUpWorld laden
    bool    combatTrackActive = false;






    bool isColliderCollidingWithWorldAtPosition(
        const glm::vec3 & testPositionColliderOwner,
        const CollisionBody &selfCollider,
        EcsDatenbank &world,
        Entity selfEntityId
    );





    std::unique_ptr<Player> player;

    glm::vec3 previousPlayerPosition = glm::vec3(0.0f);

    std::vector<Entity> entities;
    std::unordered_map<Entity, ShaderId> originalShaders;
    const float range = 50.f;

    const float maxAngle = glm::radians(40.0f);
};


#endif //GAME_ENVIROMENT_NEW2DTEXTWORLD_H
