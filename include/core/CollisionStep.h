// PhysicsStep.h (leichtgewichtig, ohne eigene Klasse)
#pragma once

#include <glm/glm.hpp>
#include <algorithm>

#include "ecs/Components.h"
#include "ecs/Ecs_Datenbank.h"





namespace ecs {
    inline void collisionStep(Ecs_Datenbank &world, float deltaTime) {

        int i = 0;
        for (auto entity : colliders) {

            i++;
        }
    }
} // namespace ecs
