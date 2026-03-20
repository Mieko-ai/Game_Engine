//
// Created by Konstantin on 14.09.2025.
//

#ifndef GAME_ENVIROMENT_CREATEENTITY_H
#define GAME_ENVIROMENT_CREATEENTITY_H
#include "EntityLoadComonents.h"
#include "ecs/EcsDatenbank.h"

class CreateEntity {
public:

    static void loadScene(std::string szene_file);

    static void loadEntity_Option(Entity entity, std::string option_sheet, glm::vec3 positiion);
};


#endif //GAME_ENVIROMENT_CREATEENTITY_H
