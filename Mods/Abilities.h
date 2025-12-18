//
// Created by Konstantin on 06.12.2025.
//

#ifndef GAME_ENVIROMENT_ABILITIES_H
#define GAME_ENVIROMENT_ABILITIES_H


class Abilities {
public:

    Abilities();

    virtual void useAbility();

    virtual void updateAbility(float deltaTime);


    virtual ~Abilities();

    bool isAbilityActive = false;

};


#endif //GAME_ENVIROMENT_ABILITIES_H