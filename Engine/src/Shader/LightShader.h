//
// Created by Konstantin on 04.04.2026.
//

#ifndef GAME_ENGINE_LIGHTSHADER_H
#define GAME_ENGINE_LIGHTSHADER_H
#include <Ecs/EcsDatenbank.h>
#include "Render/Shader.h"
#include <core/SnapshotBuilder.h>


class LightShader {
public:
    void update(ecs::EcsDatenbank &ecs_datenbank);

    void addEntity(Entity entity);
    void resetList();
    void setLights(Shader &shader);


    ShaderType targetType = ShaderType::LIGHT_SHADER;
    ShaderType targetType2 = ShaderType::COLOUR_SHADER;
    float lightRange     = 20.0f;
    float lightIntensity = 1.0f;
    float ambient        = 0.05f;
private:
    SnapshotBuilder<std::vector<glm::vec3>> lightPositions;
    std::vector<Entity> light_entities;
};



#endif //GAME_ENGINE_LIGHTSHADER_H
