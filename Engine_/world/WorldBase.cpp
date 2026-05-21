//
// Created by Konstantin on 18.05.2026.
//

#include "WorldBase.h"


WorldBase::WorldBase(Window &window) : ecs_datenbank(), window(window), inputManager(window) {
    assert("engine_ ist used");
}

void WorldBase::startUpdateLoop() {
    updateLoop = std::make_unique<GameLoop>(this);
    updateLoop->start();
}


void WorldBase::setUpWorld() {
    camera = Camera(glm::vec3(0, 10, 15.74));
}


void WorldBase::onUpdate(float deltaTime) {

}

void WorldBase::onRender(double deltaTime) {

}

