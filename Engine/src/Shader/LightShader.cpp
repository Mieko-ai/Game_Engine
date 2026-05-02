//
// Created by Konstantin on 04.04.2026.
//

#include "LightShader.h"

void LightShader::update(ecs::EcsDatenbank &ecs_datenbank) {
    std::vector<glm::vec3> light_positions;
    for (Entity entity : light_entities) {
        auto &transformation = ecs_datenbank.transforms.get(entity);
        light_positions.push_back(transformation.position);
    }
    lightPositions.buildSnapshot(light_positions);
}

void LightShader::addEntity(Entity entity) {
    if (light_entities.size() < 16) {
        light_entities.push_back(entity);
    }
}

void LightShader::resetList() {
    light_entities.clear();

}

void LightShader::setLights(Shader &shader) {
    if (!lightPositions.hasSnapshot()) return;

    const std::vector<glm::vec3>& light_positions = lightPositions.getSnapshot();
    const int count = static_cast<int>(light_positions.size());

    shader.setFloat("uAmbient", ambient);
    shader.setInt("uLightCount", count);


    for (int i = 0; i < count; i++) {
        std::string base = "uLightPos[" + std::to_string(i) + "]";
        shader.setVec2(base, glm::vec2(light_positions[i].x, light_positions[i].y));
        shader.setFloat("uLightRange["     + std::to_string(i) + "]", lightRange);
        shader.setFloat("uLightIntensity[" + std::to_string(i) + "]", lightIntensity);
    }
}
