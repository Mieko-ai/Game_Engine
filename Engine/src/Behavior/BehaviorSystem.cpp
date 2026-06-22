//
// Created by Konstantin on 31.03.2026.
//

#include "BehaviorSystem.h"
#include "core/MathComponents.h"
#include "core/SimpleTimer.h"
#include "Resources/CreateEntity.h"

void updateBehaviour(EcsDatenbank &ecs, InputManager &input, const std::function<void(std::string)> &onReload, float deltaTime) {
    for (Entity entity : ecs.behaviors.entities()) {
        if (!ecs.behaviors.isActive(entity)) continue; // inaktive Pool-Entities überspringen
        BehaviorComponent &bc = ecs.behaviors.get(entity);

        switch (bc.type) {
            case BehaviorType::Patrol:
                updatePatrol(entity, std::get<PatrolBehavior>(bc.data), ecs, deltaTime);
                break;
            case BehaviorType::Chase:
                updateChase(entity, std::get<ChaseBehavior>(bc.data), ecs, deltaTime);
                break;
            case BehaviorType::FollowPoint:
                updateFollowPoint(entity, std::get<FollowPointBehaviour>(bc.data), ecs, deltaTime);
                break;
            case BehaviorType::Interactable:
                updateInteractable(entity, std::get<InteractableBehavior>(bc.data), ecs, input, onReload, deltaTime);

                break;
            case BehaviorType::EventListener:
                updateEventListener(entity, std::get<EventListenerBehavior>(bc.data), ecs, deltaTime);
                break;
            case BehaviorType::None:
                break;
        }
    }
}

void updatePatrol(Entity entity, PatrolBehavior &behavior, EcsDatenbank &ecs, float deltaTime) {
    if (!ecs.transforms.has(entity)) return;

    // ── Patrol-Projektil Sonderpfad ──────────────────────────────────────────
    if (ecs.group.has(entity) && ecs.group.get(entity).value == "Patrol_projektile") {
        SimpleTimer& timer = patrol_projektile_timer[entity];

        if (timer.isFinished()) {
            // Flug+Wartezeit vorbei → zurück in Pool
            timer.stop();
            ecs.behaviors.setActive(entity, false);
            ecs.shader_key.setActive(entity, false);
            ecs.colliders.setActive(entity, false);
            Entity par = getParentSafe(entity);
            if (par != kInvalidEntity && ecs.transforms.has(par))
                ecs.transforms.get(entity).position = ecs.transforms.get(par).position;
            return;
        }

        if (!timer.isRunning()) {
            // Pool-Zustand (nie abgefeuert / nach Reset) → selbst deaktivieren
            ecs.behaviors.setActive(entity, false);
            ecs.colliders.setActive(entity, false);
            ecs.shader_key.setActive(entity, false);
            return;
        }

        // Timer läuft → Projektil ist im Flug
        if (behavior.waypoints.size() < 2) return;
        Transformation& tr = ecs.transforms.get(entity);
        glm::vec2 target   = behavior.waypoints[1];
        glm::vec2 toTarget = target - glm::vec2(tr.position.x, tr.position.y);
        float dist         = glm::length(toTarget);

        if (dist < 0.1f) {
            // Ziel erreicht → unsichtbar + keine Kollision, Timer läuft als Wartezeit weiter
            ecs.shader_key.setActive(entity, false);
            ecs.colliders.setActive(entity, false);
            return;
        }

        glm::vec2 dir = glm::normalize(toTarget);
        tr.position.x += dir.x * behavior.speed * deltaTime;
        tr.position.y += dir.y * behavior.speed * deltaTime;
        return;
    }

    // ── Normale Patrol-Bewegung ───────────────────────────────────────────────
    if (behavior.waypoints.empty()) return;

    Transformation& transformation = ecs.transforms.get(entity);

    const bool shootingActive = behavior.isPlacing || behavior.isCharging || behavior.isFiring;

    if (behavior.waitTimer > 0.0f) {
        behavior.waitTimer -= deltaTime;
        if (ecs.animation.has(entity) && !ecs.animation.isDeathActive(entity))
            ecs.animation.setLoop(entity, "idle");
    } else if (shootingActive) {
        // Während Placement/Charge/Fire: stehenbleiben
    } else {
        glm::vec2 target   = behavior.waypoints[behavior.currentIndex];
        glm::vec2 toTarget = target - glm::vec2(transformation.position.x, transformation.position.y);
        float distance     = glm::length(toTarget);

        if (distance < 0.1f) {
            behavior.waitTimer = behavior.waitTime;

            int nextIndex = behavior.currentIndex + behavior.direction;
            if (nextIndex >= (int)behavior.waypoints.size() || nextIndex < 0) {
                if (behavior.loop) {
                    behavior.direction    *= -1;
                    behavior.currentIndex += behavior.direction;
                }
            } else {
                behavior.currentIndex = nextIndex;
            }
        } else {
            glm::vec2 dir = glm::normalize(toTarget);
            transformation.position.x += dir.x * behavior.speed * deltaTime;
            transformation.position.y += dir.y * behavior.speed * deltaTime;

            if (std::abs(dir.x) > 0.001f) {
                transformation.scale.x = (dir.x > 0.0f)
                    ?  std::abs(transformation.scale.x)
                    : -std::abs(transformation.scale.x);
            }
            if (ecs.animation.has(entity) && !ecs.animation.isDeathActive(entity))
                ecs.animation.setLoop(entity, "run");
        }
    }

    // ── Schuss-Logik für Enemies ──────────────────────────────────────────────
    if (!(ecs.group.has(entity) && ecs.group.get(entity).value == "Enemy")) return;

    // Target lazy suchen
    if (!ecs.transforms.has(behavior.targetEntity) && !behavior.targetGroup.empty()) {
        behavior.targetEntity = kInvalidEntity;
        for (Entity e : ecs.group.entities()) {
            if (ecs.group.get(e).value == behavior.targetGroup) {
                behavior.targetEntity = e;
                break;


            }
        }
    }




    std::vector<Entity>& shoot_projektiles = getChildren(entity);

    // Stale Pool bereinigen
    if (!shoot_projektiles.empty() && !ecs.entityManager.isAlive(shoot_projektiles[0])) {
        for (Entity proj : shoot_projektiles) childToParent.erase(proj);
        shoot_projektiles.clear();
        behavior.isPlacing  = false;
        behavior.isWaiting  = false;
        behavior.placementIndex = 0;
    }

    // Pool einmalig anlegen (Patrol-Projektile)
    if (shoot_projektiles.empty()) {
        for (int i = 0; i < behavior.shootProjectileCount; i++) {
            Entity proj_entity = ecs.entityManager.createEntity();
            CreateEntity::loadEntity_withStyleTag(proj_entity, "assets/objekte/patrol_projectile.option");
            addChild(entity, proj_entity);
        }
    }

    // ── Abkühlzeit nach letztem Schuss ───────────────────────────────────────
    if (behavior.isWaiting) {
        behavior.shootWaitTimer -= deltaTime;
        if (behavior.shootWaitTimer <= 0.0f) {
            behavior.isWaiting          = false;
            behavior.shootCooldownTimer = 0.0f;
        }
        return;
    }

    // ── Fire-Phase: Projektile nacheinander abschießen ────────────────────────
    if (behavior.isFiring) {
        // Erstes sofort, danach 0.1s Abstand
        if (behavior.fireIndex > 0) {
            behavior.fireDelayTimer += deltaTime;
            if (behavior.fireDelayTimer < 0.1f) return;
            behavior.fireDelayTimer = 0.0f;
        }

        if (behavior.fireIndex < (int)shoot_projektiles.size()) {
            Entity proj = shoot_projektiles[behavior.fireIndex];
            if (ecs.transforms.has(proj)) {
                float flightTime = (behavior.projectileSpeed > 0.0f)
                    ? behavior.projectileDistance / behavior.projectileSpeed + behavior.projectileWaitTime
                    : behavior.projectileWaitTime;
                ecs.behaviors.setActive(proj, true);
                ecs.shader_key.setActive(proj, true);
                ecs.colliders.setActive(proj, true);
                patrol_projektile_timer[proj].start(flightTime);
            }
            behavior.fireIndex++;
        }

        if (behavior.fireIndex >= (int)shoot_projektiles.size()) {
            behavior.isFiring       = false;
            behavior.isWaiting      = true;
            behavior.shootWaitTimer = behavior.shootCooldown;
        }
        return;
    }

    // ── Charge-Phase: Warten nach Placement, vor erstem Schuss ───────────────
    if (behavior.isCharging) {
        behavior.chargeTimer -= deltaTime;
        if (behavior.chargeTimer <= 0.0f) {
            behavior.isCharging     = false;
            behavior.isFiring       = true;
            behavior.fireIndex      = 0;
            behavior.fireDelayTimer = 0.0f;
        }
        return;
    }

    // ── Placement-Phase: Projektile sequenziell aufstellen ───────────────────
    if (behavior.isPlacing) {
        // Erstes Projektil sofort platzieren, danach je 0.1s Abstand
        if (behavior.placementIndex > 0) {
            behavior.placementDelayTimer += deltaTime;
            if (behavior.placementDelayTimer < 0.1f) return;
            behavior.placementDelayTimer = 0.0f;
        }

        if (behavior.placementIndex < (int)shoot_projektiles.size()) {
            Entity proj = shoot_projektiles[behavior.placementIndex];
            if (ecs.transforms.has(proj)) {
                int   N     = behavior.shootProjectileCount;
                float angle = (N > 1)
                    ? (behavior.reachAngle / 2.0f - behavior.reachAngle / float(N - 1) * float(behavior.placementIndex))
                    : 0.0f;


                glm::vec3 rotatedDir = rotatePointAroundCenter(
                    glm::vec3(0.0f),
                    behavior.cachedDirection,
                    glm::vec3(0.0f, 0.0f, 1.0f), 
                    glm::radians(angle)
                );
                if (glm::length(rotatedDir) > 0.0001f)
                    rotatedDir = glm::normalize(rotatedDir);

                glm::vec3 spawnPos  = behavior.cachedEnemiePos + rotatedDir * 1.0f;
                glm::vec3 targetPos = spawnPos + rotatedDir * behavior.projectileDistance;

                ecs.transforms.get(proj).position = spawnPos;
                float projAngle = std::atan2(rotatedDir.y, rotatedDir.x);
                ecs.transforms.get(proj).rotation = glm::angleAxis(projAngle, glm::vec3(0.0f, 0.0f, 1.0f));

                PatrolBehavior& pb = std::get<PatrolBehavior>(ecs.behaviors.get(proj).data);
                pb.waypoints.clear();
                pb.waypoints.push_back({spawnPos.x,  spawnPos.y});
                pb.waypoints.push_back({targetPos.x, targetPos.y});
                pb.currentIndex = 1;
                pb.loop         = false;
                pb.speed        = behavior.projectileSpeed;
                pb.waitTime     = behavior.projectileWaitTime;

                ecs.shader_key.setActive(proj, true);
            }
            behavior.placementIndex++;
        }

        if (behavior.placementIndex >= (int)shoot_projektiles.size()) {
            behavior.isPlacing   = false;
            behavior.isCharging  = true;
            behavior.chargeTimer = behavior.preFireWaitTime;
        }
        return;
    }

    // ── Reichweiten-Check: nur schießen wenn Spieler nah genug ───────────────
    glm::vec3 enemiePos = ecs.transforms.get(entity).position;
    if (ecs.transforms.has(behavior.targetEntity)) {
        glm::vec3 toTarget = ecs.transforms.get(behavior.targetEntity).position - enemiePos;
        if (glm::length(toTarget) > behavior.range) return;
    }

    // ── Cooldown zählen → Placement starten ──────────────────────────────────
    behavior.shootCooldownTimer += deltaTime;
    if (behavior.shootCooldownTimer < behavior.shootCooldown) return;

    // Prüfen ob alle Projektile im Pool sind (Timer weder laufend noch abgelaufen)
    int freeCount = 0;
    for (Entity proj : shoot_projektiles) {
        if (!ecs.transforms.has(proj)) continue;
        SimpleTimer& t = patrol_projektile_timer[proj];
        if (!t.isRunning() && !t.isFinished())
            freeCount++;
    }
    if (freeCount < (int)shoot_projektiles.size()) return; // noch Projektile im Flug oder Wartezeit

    // Richtung zum Ziel berechnen und cachen
    glm::vec3 direction = glm::vec3(1.0f, 0.0f, 0.0f);
    if (ecs.transforms.has(behavior.targetEntity)) {
        glm::vec3 toTarget = ecs.transforms.get(behavior.targetEntity).position - enemiePos;
        if (glm::length(toTarget) > 0.0001f)
            direction = glm::normalize(toTarget);
    } else {
        float facing = ecs.transforms.get(entity).scale.x >= 0.0f ? 1.0f : -1.0f;
        direction = glm::vec3(facing, 0.0f, 0.0f);
    }

    behavior.cachedEnemiePos    = enemiePos;
    behavior.cachedDirection    = direction;
    behavior.isPlacing          = true;
    behavior.placementIndex     = 0;
    behavior.placementDelayTimer = 0.0f;
    behavior.shootCooldownTimer  = 0.0f;

    if (ecs.animation.has(entity) && !ecs.animation.isDeathActive(entity)) {
        if (!ecs.animation.playOneShot(entity, "shoot"))
            ecs.animation.setLoop(entity, "idle");
    }
}

void updateChase(Entity entity, ChaseBehavior &behavior, EcsDatenbank &ecs, float deltaTime) {
    if (!ecs.transforms.has(entity)) return;

    // Projektil-Sonderpfad: VOR dem Range-Check, damit Reset/Pool unabhängig von Distanz läuft
    if (ecs.group.has(entity) && ecs.group.get(entity).value == "Chase_projektile") {
        SimpleTimer& timer = chase_projektile_timer[entity];
        if (timer.isFinished()) {
            // Timer abgelaufen: Position zurücksetzen und in Pool legen
            timer.stop();
            ecs.behaviors.setActive(entity, false);
            ecs.shader_key.setActive(entity, false);
            ecs.colliders.setActive(entity, false); // Kollision deaktivieren (kein Treffer bei Pool-Position)
            Entity par = getParentSafe(entity);
            if (par != kInvalidEntity && ecs.transforms.has(par))
                ecs.transforms.get(entity).position = ecs.transforms.get(par).position;
            return;
        } else if (!timer.isRunning()) {
            // Pool-Zustand (noch nie abgeschossen / nach Reset): sofort deaktivieren
            ecs.behaviors.setActive(entity, false);
            ecs.colliders.setActive(entity, false);
            ecs.shader_key.setActive(entity, false); // Render deaktivieren (verhindert Flicker bei Startposition 0,0,0)
            return;
        }
        // timer.isRunning() == true: Projektil ist im Flug → normale Chase-Logik ausführen
    }

    // Target per Gruppe suchen, falls noch nicht gesetzt oder ungültig
    if (!ecs.transforms.has(behavior.targetEntity) && !behavior.targetGroup.empty()) {
        behavior.targetEntity = kInvalidEntity;
        for (Entity e : ecs.group.entities()) {
            if (ecs.group.get(e).value == behavior.targetGroup) {
                behavior.targetEntity = e;
                break;
            }
        }
    }
    if (!ecs.transforms.has(behavior.targetEntity)) return;

    // Fähigkeits-Pause — friert Chase komplett ein
    if (behavior.abilityPauseTimer > 0.0f) {
        behavior.abilityPauseTimer -= deltaTime;
        behavior.fleeDelayTimer  = 0.0f;
        behavior.stopDelayTimer  = 0.0f;
        return;
    }

    // Override-Timer herunterzählen — Basiswerte werden nicht angefasst
    if (behavior.overrideTimer > 0.0f) {
        behavior.overrideTimer -= deltaTime;
        if (behavior.overrideTimer <= 0.0f) {
            behavior.overrideTimer        = 0.0f;
            behavior.overrideStopDistance = -1.0f;
        }
    }

    float effectiveStop = (behavior.overrideStopDistance >= 0.0f)
                          ? behavior.overrideStopDistance
                          : behavior.stopDistance;

    Transformation& myTransform  = ecs.transforms.get(entity);
    Transformation& tgtTransform = ecs.transforms.get(behavior.targetEntity);

    glm::vec2 myPos  = {myTransform.position.x,  myTransform.position.y};
    glm::vec2 tgtPos = {tgtTransform.position.x, tgtTransform.position.y};
    float     dist   = glm::length(tgtPos - myPos);

    glm::vec2 dir = (dist > 0.001f) ? glm::normalize(tgtPos - myPos) : glm::vec2(1.0f, 0.0f);

    // Orbitpunkt: exakt effectiveStop vom Spieler entfernt, in Richtung des Enemys.
    // Chase und Flee zielen auf denselben Punkt → kein Oszillieren möglich.
    glm::vec2 orbitPoint = tgtPos - dir * effectiveStop;

    // Standard: stehenbleiben
    behavior.moveTarget = myPos;

    if (dist > behavior.range) {
        // Außerhalb Range: stehenbleiben (stopDelay verhindert Flackern)
        behavior.stopDelayTimer += deltaTime;
        behavior.fleeDelayTimer  = 0.0f;
        if (ecs.animation.has(entity) && !ecs.animation.isDeathActive(entity))
            ecs.animation.setLoop(entity, "idle");
    } else {
        behavior.stopDelayTimer = 0.0f;

        if (dist < effectiveStop) {
            // Zu nah: erst nach fleeDelay wegbewegen (Spieler-Zeitfenster)
            behavior.fleeDelayTimer += deltaTime;
            if (behavior.fleeDelayTimer >= behavior.fleeDelay)
                behavior.moveTarget = orbitPoint;
        } else {
            // Chase-Zone: zum Orbitpunkt bewegen
            behavior.fleeDelayTimer = 0.0f;
            behavior.moveTarget = orbitPoint;
        }

        // Angriff: Enemy schießt sobald Spieler in Range ist
        if (ecs.group.has(entity) && ecs.group.get(entity).value == "Enemy") {
            behavior.shootCooldownTimer += deltaTime;

            std::vector<Entity>& shoot_projektiles = getChildren(entity);

            // Stale Pool bereinigen (nach World-Reload: globale Map hat alte IDs, neues ECS ist leer)
            if (!shoot_projektiles.empty() && !ecs.entityManager.isAlive(shoot_projektiles[0])) {
                for (Entity proj : shoot_projektiles) childToParent.erase(proj);
                shoot_projektiles.clear();
            }

            // Pool einmalig anlegen
            if (shoot_projektiles.empty()) {
                for (int i = 0; i < behavior.shootProjectileCount; i++) {
                    Entity proj_entity = ecs.entityManager.createEntity();
                    CreateEntity::loadEntity_withStyleTag(proj_entity, "assets/objekte/shoot_projectile.option");

                    addChild(entity, proj_entity);
                }
            }


            // Cooldown abwarten, dann freies und geladenes Projektil suchen und abfeuern
            if (behavior.shootCooldownTimer >= behavior.shootCooldown) {
                Entity current_shoot_projektile = kInvalidEntity;
                for (Entity proj : shoot_projektiles) {
                    // Nur bereits geladene Projektile (transform muss existieren)
                    if (!ecs.transforms.has(proj)) continue;
                    if (!chase_projektile_timer[proj].isRunning() && !chase_projektile_timer[proj].isFinished()) {
                        current_shoot_projektile = proj;
                        break;
                    }
                }

                if (current_shoot_projektile != kInvalidEntity) {
                    glm::vec3 playerPos = ecs.transforms.get(behavior.targetEntity).position;
                    glm::vec3 enemiePos = ecs.transforms.get(entity).position;
                    glm::vec3 direction = playerPos - enemiePos;
                    if (glm::length(direction) > 0.0001f)
                        direction = glm::normalize(direction);
                    else
                        direction = glm::vec3(1.0f, 0.0f, 0.0f);

                    ecs.transforms.get(current_shoot_projektile).position = enemiePos + direction * 1.0f;
                    ecs.shader_key.setActive(current_shoot_projektile, true);
                    ecs.behaviors.setActive(current_shoot_projektile, true);
                    ecs.colliders.setActive(current_shoot_projektile, true); // Kollision reaktivieren
                    chase_projektile_timer[current_shoot_projektile].start(5.0f);
                    behavior.shootCooldownTimer = 0.0f;

                    if (ecs.animation.has(entity) && !ecs.animation.isDeathActive(entity))
                        ecs.animation.playOneShot(entity, "shoot");
                }

            }
        }
    }

    // Animation + Sprite-Flip für Chase-Entities (nicht für Projektile)
    if (!(ecs.group.has(entity) && ecs.group.get(entity).value == "Chase_projektile")) {
        glm::vec2 moveDelta = behavior.moveTarget - myPos;
        bool isMoving = glm::length(moveDelta) > 0.05f;

        if (ecs.animation.has(entity) && !ecs.animation.isDeathActive(entity))
            ecs.animation.setLoop(entity, isMoving ? "run" : "idle");

        if (isMoving && std::abs(moveDelta.x) > 0.001f) {
            myTransform.scale.x = (moveDelta.x > 0.0f)
                ?  std::abs(myTransform.scale.x)
                : -std::abs(myTransform.scale.x);
        }
    }

    glm::vec2 newPos;
    if (ecs.group.has(entity) && ecs.group.get(entity).value == "Chase_projektile") {
        glm::vec3 newPos3 = moveTowards(
            glm::vec3(myPos.x, myPos.y, 0.0f),
            glm::vec3(behavior.moveTarget.x, behavior.moveTarget.y, 0.0f),
            behavior.speed, deltaTime
        );
        newPos = glm::vec2(newPos3.x, newPos3.y);
    } else {
        newPos = smoothstep(myPos, behavior.moveTarget, behavior.lerpSpeed, deltaTime);
    }
    myTransform.position.x = newPos.x;
    myTransform.position.y = newPos.y;
}

void updateFollowPoint(Entity entity, FollowPointBehaviour &behavior, EcsDatenbank &ecs, float deltaTime) {
    ecs.transforms.get(entity).position = lerp(
        ecs.transforms.get(entity).position,
        behavior.chasePoint,
        5.0f * deltaTime
    );
}


void updateInteractable(Entity entity, InteractableBehavior &behavior, EcsDatenbank &ecs, InputManager &input, const std::function<void(std::string)> &onReload, float deltaTime) {
    if (!ecs.transforms.has(entity)) return;

    // Player lazy suchen
    if (!ecs.transforms.has(behavior.playerEntity)) {
        behavior.playerEntity = kInvalidEntity;
        for (Entity e : ecs.group.entities()) {
            if (ecs.group.get(e).value == "Player") {
                behavior.playerEntity = e;
                break;
            }
        }
    }
    if (!ecs.transforms.has(behavior.playerEntity)) return;

    const glm::vec3& myPos     = ecs.transforms.get(entity).position;
    const glm::vec3& playerPos = ecs.transforms.get(behavior.playerEntity).position;
    float dist = glm::length(playerPos - myPos);

    if (dist > behavior.radius) return;



    

    // Spieler ist in Reichweite — auf Gamepad B warten
    if (input.isGamepadButtonPressed(GLFW_GAMEPAD_BUTTON_A)) {
        if (ecs.animation.hasActiveCallback(entity)) return;
        if (ecs.animation.has(entity)) {
            ecs.animation.onAnimationFinished(entity, "interact", [&ecs, onReload, scene = behavior.onInteract](Entity e) {
                ecs.animation.onAnimationFinished(e, "interact_finished", [onReload, scene](Entity) {
                    if (onReload) onReload(scene);


                });
            });
        }
    }
}

void updateEventListener(Entity entity, EventListenerBehavior &behavior, EcsDatenbank &ecs, float deltaTime) {
    // TODO

}


void addChild(Entity parent, Entity child) {
    parentToChildren[parent].push_back(child);
    childToParent[child] = parent;
}

Entity getParentSafe(Entity child) {
    auto it = childToParent.find(child);
    if (it != childToParent.end())
        return it->second;

    return kInvalidEntity; // oder INVALID_ENTITY
}

std::vector<Entity> &getChildren(Entity parent) {
    return parentToChildren[parent];
}