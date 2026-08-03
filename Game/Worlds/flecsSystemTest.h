//
// Created by Konstantin on 20.05.2026.
//

#ifndef GAME_ENGINE_FLECSSYSTEMTEST_H
#define GAME_ENGINE_FLECSSYSTEMTEST_H

#include "world/TerrainWorld.h"
#include <memory>
#include <unordered_map>
#include "../Player.h"


class Player;

class flecsSystemTest : public TerrainWorld{
public:
    flecsSystemTest(Window &window);


    ~flecsSystemTest() override;
    void setUpWorld() override;

    void onUpdate(float deltaTime) override;
    void onRender(double deltaTime) override;
    void reload() override;
private:
    void loadChunks();

    std::unique_ptr<Player> player;


    glm::vec3 previousPlayerPosition = glm::vec3(0.0f);
    std::vector<Entity> entities{};
};


#endif //GAME_ENGINE_FLECSSYSTEMTEST_H
