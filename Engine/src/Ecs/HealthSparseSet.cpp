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

// Setzt Position und Scale einer HP-Entity — genutzt beim Spawn und beim Update
static void applyHealthPointTransform(Entity hp, glm::vec3 localPos,
                                      glm::vec3 parentScale, ecs::EcsDatenbank &ecs)
{
    ecs::Transformation t{};
    t.position = localPos;
    t.scale    = glm::vec3(1.0f) / parentScale;
    if (ecs.transforms.has(hp))
        ecs.transforms.get(hp) = t;
    else
        ecs.transforms.insert(hp, t);
}

static void spawnHealthPointEntity(Entity hp, Entity parent,
                                   ecs::SparseSet<ecs::Parent> &parentSparseSet,
                                   ecs::EcsDatenbank &ecs)
{
    parentSparseSet.insert(hp, ecs::Parent{parent});
    // Scale 0 → Entity versteckt, bis updateHealthPointPositions den korrekten Scale setzt.
    // Ohne das würde die Entity den Parent-Scale erben und falsch groß erscheinen.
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

        glm::vec3 parentScale = ecs.transforms.has(entity)
            ? ecs.transforms.getWorldTransformation(entity).scale
            : glm::vec3(1.0f);

        for (Entity hp : hps) {
            glm::vec3 offset = randomHealthPointOffset();
            if (!ecs.mesh_key.has(hp)) {
                // Noch nicht geladen → laden anstoßen, aber Entity versteckt lassen (scale 0).
                // Der Loader überschreibt den Transform async → falsche Scale für 1 Frame möglich.
                // Nächster updateHealthPointPositions-Aufruf (mesh_key dann vorhanden) korrigiert das.
                CreateEntity::loadEntity_Option(hp, "assets/objekte/health.option", offset);
                ecs.transforms.get(hp).scale = glm::vec3(0.0f);
            } else {
                // Bereits geladen → korrekten Scale setzen
                applyHealthPointTransform(hp, offset, parentScale, ecs);
            }
        }
    }
}

void HealthSparseSet::correctHealthPointScales(ecs::EcsDatenbank &ecs) {
    for (Entity entity : this->entities()) {
        ecs::Health &health = this->get(entity);

        glm::vec3 parentScale = ecs.transforms.has(entity)
            ? ecs.transforms.getWorldTransformation(entity).scale
            : glm::vec3(1.0f);
        glm::vec3 expectedScale = glm::vec3(1.0f) / parentScale;

        std::stack<Entity> temp = health.healthpoints;
        while (!temp.empty()) {
            Entity hp = temp.top(); temp.pop();
            if (ecs.mesh_key.has(hp) && ecs.transforms.has(hp))
                ecs.transforms.get(hp).scale = expectedScale;
        }
    }
}

void HealthSparseSet::setHealth(Entity entity, float newHealth, ecs::EcsDatenbank &ecs) {
    if (newHealth <= 0) return;

    if (!this->has(entity)) {
        std::stack<Entity> healthpoints;
        for (int i = 0; i < static_cast<int>(newHealth); i++) {
            Entity hp = entityManager.createEntity();
            spawnHealthPointEntity(hp, entity, parentSparseSet, ecs);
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
                ecs.destroyEntity(hp);
            }
        } else if (diff < 0) {
            for (int i = 0; i < -diff; i++) {
                Entity hp = entityManager.createEntity();
                spawnHealthPointEntity(hp, entity, parentSparseSet, ecs);
                health.healthpoints.push(hp);
            }
        }
        health.value = newHealth;
    }
}