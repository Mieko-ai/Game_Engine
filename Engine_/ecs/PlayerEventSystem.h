//
// Created by Konstantin on 09.06.2026.
//
// Spieler-Event-System.
// Der Spieler kann pro Frame ein Event setzen; Systeme reagieren darauf
// und entfernen es anschließend (OneShot-Semantik).
//
// Verwendung (Spieler setzt Event):
//   playerEntity.set<PlayerEvent>({PlayerEventType::Jump});
//
// System das Events verarbeitet:
//   world.system<PlayerEvent>("PlayerEventHandler")
//        .kind(flecs::OnUpdate)
//        .each([](flecs::entity e, PlayerEvent& ev) {
//            // ... reagieren
//            e.remove<PlayerEvent>(); // Event konsumieren
//        });
//

#pragma once
#include "../core/ME_Plugin.h"

// ─────────────────────────────────────────────────────────────────────────────
//  Bekannte Spieler-Events
// ─────────────────────────────────────────────────────────────────────────────

enum class PlayerEventType : uint32_t {
    None = 0,

    // Bewegung
    Jump,
    Dash,
    Roll,
    WallJump,

    // Fähigkeiten
    GrapplingHook,
    MiniTeleport,

    // Zustand
    Hurt,
    Death,
    Land,         // landet auf dem Boden
    WallSlide,

    // Interaktion
    Interact,

    // Erweiterungspunkt – eigene Events ab hier
    Custom = 0x1000,
};

// ─────────────────────────────────────────────────────────────────────────────
//  PlayerEvent-Komponente
//  Wird an die Spieler-Entity gehängt; nach Verarbeitung entfernt.
// ─────────────────────────────────────────────────────────────────────────────

struct PlayerEvent {
    PlayerEventType type    = PlayerEventType::None;
    float           value   = 0.0f; // optionaler Zahlenwert (z.B. Dash-Richtung)
    uint32_t        flags   = 0;    // optionale Flags für erweitertes Routing
};

// ─────────────────────────────────────────────────────────────────────────────
//  PlayerEventSystem-Plugin
//  Registriert ein flecs-System das Events nach der Verarbeitung aufräumt.
//  Eigene Handler werden VORHER registriert (flecs-Phasen-Reihenfolge).
// ─────────────────────────────────────────────────────────────────────────────

namespace update {

    class PlayerEventSystem : public ME_Plugin {
    public:
        void onRegister(flecs::world& world) override {
            // Aufräum-System: läuft am Ende von OnUpdate, entfernt unverarbeitete Events.
            world.system<PlayerEvent>("PlayerEventCleanup")
                .kind(flecs::PostUpdate)
                .each([](flecs::entity e, PlayerEvent&) {
                    e.remove<PlayerEvent>();
                });
        }
    };

} // namespace update