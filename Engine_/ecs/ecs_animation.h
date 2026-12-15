//
// Animations-Kette auf dem Update-Thread.
//

#ifndef GAME_ENGINE_ECS_ANIMATION_H
#define GAME_ENGINE_ECS_ANIMATION_H

#include <cstdint>
#include <string>
#include <unordered_map>

#include "core/ME_Plugin.h"
#include "resources/MeshLibary/ModelLibrary.h"

class ChunkManager; // Forward-Decl — nur fuer die Bodenabfrage der Fuss-IK
namespace ecs {
    struct AnimationLayers;
    struct FootIk;
    struct Transformation;
}

// Animation als eigenes Plugin, nicht mehr als Beiwerk des RenderSnapshots.
//
// Einordnung: NACH ecs_movement (die Position steht dann endgueltig) und VOR
// ecs_rendersnapshot (dort entsteht die Matrixpalette). Alle Systeme der Engine
// liegen in flecs::OnUpdate, es gibt keine DependsOn-Beziehungen — die
// Reihenfolge ergibt sich ALLEIN aus der Reihenfolge der addPlugin-Aufrufe in
// WorldBase::setUpWorld. Deshalb muss die Registrierung dort zwischen
// ecs_movement und ecs_rendersnapshot stehen; aus einer abgeleiteten Welt
// registriert laeuft sie hinter dem Snapshot und waere einen Frame zu spaet.
class ecs_animation : public ME_Plugin {
public:
    // Der ChunkManager wird nur fuer den Bodenstrahl der Fuss-IK gebraucht.
    // Ohne ihn laeuft die Animationskette normal, nur ohne Gelaendeanpassung.
    explicit ecs_animation(ChunkManager* chunks = nullptr) : chunkManager_(chunks) {}

    void onRegister(flecs::world& world) override;

private:
    // Was die Zustandsmaschine zwischen zwei Ticks behalten muss. Liegt
    // bewusst neben dem ECS (wie animationBlendStates_ im RenderSnapshot):
    // ein ensure<T>() mitten in der Iteration wuerde die Entity in eine andere
    // flecs-Tabelle verschieben und die laufende Iteration entwerten.
    struct LocomotionRuntime {
        float       airborneStartY   = 0.0f; // hoechster Punkt des Flugs
        bool        airborneFromJump = false;
        float       oneShotRemaining = 0.0f; // Restlaufzeit eines One-Shots
        std::string oneShotState;
        uint64_t    lastFrame = 0;
    };

    void updateLocomotionStates(float deltaTime);
    // Basisclip abtasten, Cross-Fade fahren, Layer darueberlegen und die
    // globalen Matrizen aufbauen. Ergebnis landet in ecs::SkeletalPose.
    void updatePoses(float deltaTime);
    void applyLayers(flecs::entity entity, const ModelAsset& model,
                     float deltaTime, ModelLocalPose& base);
    // Beine an den Boden setzen. Arbeitet auf der FERTIGEN Pose (braucht die
    // globalen Matrizen) und baut sie danach neu auf.
    void applyFootIk(ecs::FootIk& ik, const ModelAsset& model,
                     const ecs::Transformation& transform,
                     bool grounded, ModelPoseScratch& pose, float deltaTime);

    std::unordered_map<flecs::entity_t, LocomotionRuntime> locomotion_;
    uint64_t      frameCounter_ = 0;
    flecs::world* world_ = nullptr;
    ChunkManager* chunkManager_ = nullptr;

    // Arbeitspuffer, ueber alle Entities wiederverwendet: pro Frame neu zu
    // allozieren waere bei 81 Gelenken spuerbar.
    ModelLocalPose baseScratch_;
    ModelLocalPose layerScratch_;
    ModelLocalPose referenceScratch_;
};

#endif //GAME_ENGINE_ECS_ANIMATION_H
