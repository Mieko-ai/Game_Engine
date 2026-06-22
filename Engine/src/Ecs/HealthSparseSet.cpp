//
// Created by Konstantin on 31.03.2026.
//

#include "HealthSparseSet.h"
#include "Ecs/EcsDatenbank.h"
#include "Resources/CreateEntity.h"
#include <random>

static constexpr float minHealthPointDistance = 0.8f;
static constexpr float maxHealthPointDistance = 1.2f;

static glm::vec3 randomHealthPointOffset() {
    static std::mt19937 rng(std::random_device{}());
    std::uniform_real_distribution<float> angleDist(0.0f, 2.0f * glm::pi<float>());
    std::uniform_real_distribution<float> elevDist(0.0f, glm::half_pi<float>());
    std::uniform_real_distribution<float> distDist(minHealthPointDistance, maxHealthPointDistance);

    float azimuth   = angleDist(rng);  // 0..2π  (horizontaler Winkel)
    float elevation = elevDist(rng);   // 0..π/2 (nur obere Halbkugel → Y immer > 0)
    float distance  = distDist(rng);   // Abstand zum Parent in [min, max]

    return glm::vec3(
        std::sin(elevation) * std::cos(azimuth),
        std::cos(elevation),
        std::sin(elevation) * std::sin(azimuth)
    ) * distance;
}

static constexpr float healthPointBaseScale = 0.2f; // muss mit health.style scale übereinstimmen

void HealthSparseSet::setPosition(ecs::EcsDatenbank &ecs, Entity hp, glm::vec3 pos) {
    if (ecs.behaviors.has(hp) &&
        ecs.behaviors.get(hp).type == ecs::BehaviorType::FollowPoint)
    {
        std::get<ecs::FollowPointBehaviour>(ecs.behaviors.get(hp).data).chasePoint = pos;
    } else if (!ecs.behaviors.has(hp)) {
        ecs.behaviors.insert(hp, ecs::BehaviorComponent{
            ecs::BehaviorType::FollowPoint,
            ecs::FollowPointBehaviour{ pos }
        });
    }
}

static void applyHealthPointTransform(Entity hp, glm::vec3 worldPos,
                                      ecs::EcsDatenbank &ecs, HealthSparseSet &self)
{
    self.setPosition(ecs, hp, worldPos);
    ecs.transforms.get(hp).scale = glm::vec3(healthPointBaseScale);
}

static void spawnHealthPointEntity(Entity hp, ecs::EcsDatenbank &ecs)
{
    // Kein Parent — HP-Entity bewegt sich unabhängig per FollowPoint-Behavior
    ecs::Transformation t{};
    t.scale = glm::vec3(0.0f);
    ecs.transforms.insert(hp, t);
}


void HealthSparseSet::updateHealthPointPositions(ecs::EcsDatenbank &ecs) {
    for (Entity entity : this->entities()) {
        ecs::Health &health = this->get(entity);

        std::stack<Entity> temp = health.healthpoints;
        std::vector<Entity> hps;
        while (!temp.empty()) { hps.push_back(temp.top()); temp.pop(); }

        if (hps.empty()) continue;

        glm::vec3 parentWorldPos = ecs.transforms.has(entity)
            ? ecs.transforms.getWorldTransformation(entity).position
            : glm::vec3(0.0f);

        for (Entity hp : hps) {
            // Offset einmal zufällig generieren und merken, danach jeden Frame wiederverwenden
            if (hpOffsets.find(hp) == hpOffsets.end())
                hpOffsets[hp] = randomHealthPointOffset();

            glm::vec3 worldTarget = parentWorldPos + hpOffsets[hp];

            if (!ecs.mesh_key.has(hp)) {
                // Noch nicht geladen → laden anstoßen, aber Entity versteckt lassen (scale 0).
                CreateEntity::loadEntity_withStyleTag(hp, "assets/objekte/health.option", worldTarget);
                ecs.transforms.get(hp).scale = glm::vec3(0.0f);
            } else {
                // Bereits geladen → Zielposition jeden Frame aktualisieren
                applyHealthPointTransform(hp, worldTarget, ecs, *this);
            }
        }
    }
}

void HealthSparseSet::correctHealthPointScales(ecs::EcsDatenbank &ecs) {
    for (Entity entity : this->entities()) {
        ecs::Health &health = this->get(entity);

        std::stack<Entity> temp = health.healthpoints;
        while (!temp.empty()) {
            Entity hp = temp.top(); temp.pop();
            if (ecs.mesh_key.has(hp) && ecs.transforms.has(hp))
                ecs.transforms.get(hp).scale = glm::vec3(healthPointBaseScale);
        }
    }
}

void HealthSparseSet::setHealth(Entity entity, float newHealth, ecs::EcsDatenbank &ecs) {
    if (newHealth <= 0) return;

    if (!this->has(entity)) {
        std::stack<Entity> healthpoints;
        for (int i = 0; i < static_cast<int>(newHealth); i++) {
            Entity hp = entityManager.createEntity();
            spawnHealthPointEntity(hp, ecs);
            healthpoints.push(hp);
        }
        this->insert(entity, ecs::Health{newHealth, healthpoints});
    } else {
        ecs::Health &health = this->get(entity);
        int diff = static_cast<int>(health.value) - static_cast<int>(newHealth);

        if (diff > 0) {
            for (int i = 0; i < diff && !health.healthpoints.empty(); i++) {
                Entity hp = health.healthpoints.top();
                health.healthpoints.pop();
                hpOffsets.erase(hp);
                ecs.destroyEntity(hp);
            }
        } else if (diff < 0) {
            for (int i = 0; i < -diff; i++) {
                Entity hp = entityManager.createEntity();
                spawnHealthPointEntity(hp, ecs);
                health.healthpoints.push(hp);
            }
        }
        health.value = newHealth;
    }
}