//
// Created by Konstantin on 27.07.2026.
//

#include "ecs_movement.h"
#include <Ecs/EcsComponents.h>

#include "Ecs/TransformSparseSet.h"


void ecs_movement::onRegister(flecs::world &world) {
    world.system<ecs::Rigidbody, ecs::Transformation>("MovementSystem")
            .kind(flecs::OnUpdate)
            .run([](flecs::iter &it) {
                while (it.next()) {
                    auto rigidbody = it.field<ecs::Rigidbody>(0);
                    auto transform = it.field<ecs::Transformation>(1);

                    for (int i = 0; i < it.count(); i++) {

                        transform[i].position += rigidbody[i].movement;
                       // std::cout << "Entity " << i << " at position " << transform[i].position.y << std::endl;
                    }
                }
            });
}
