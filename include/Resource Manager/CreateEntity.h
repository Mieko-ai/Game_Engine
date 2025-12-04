//
// Created by Konstantin on 14.09.2025.
//

#ifndef GAME_ENVIROMENT_CREATEENTITY_H
#define GAME_ENVIROMENT_CREATEENTITY_H
#include "ecs/Ecs_Datenbank.h"
#include "../ecs/EntityManager.h"
#include "TextureManager.h"


struct StylesheetResourses {
    std::string meshname = "quad";
    ShaderType shaderID = ShaderType::NONE;
    glm::vec4 color = glm::vec4(1.0f);
    std::string name = "player.style";
    glm::vec3 scale = glm::vec3(1.0f);
    glm::vec4 rotation = glm::vec4(0.0f,0.0f,0.0f,1.0f);
    bool useTexture = false;
    TextureHandle texture_handle;
    ecs::AnimationSet animationSet = ecs::AnimationSet{};

};

class CreateEntity {

    public:

    static StylesheetResourses createEntityFromStyle(const std::string &stylePath);
};


#endif //GAME_ENVIROMENT_CREATEENTITY_H