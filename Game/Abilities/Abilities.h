//
// Created by Konstantin on 06.12.2025.
//

#ifndef GAME_ENVIROMENT_ABILITIES_H
#define GAME_ENVIROMENT_ABILITIES_H
#include "render/renderSnapshot.h"
#include "world/WorldBase.h"


class Abilities {
public:

    Abilities();

    virtual void useAbility();

    virtual void updateAbility(float deltaTime, RenderSnapshot &renderSnapShot);
    virtual void build_render_data(float deltaTime);


    virtual ~Abilities();


    bool isAbilityActive = false;

};


#endif //GAME_ENVIROMENT_ABILITIES_H