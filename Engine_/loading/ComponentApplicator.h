#pragma once
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

#include <flecs.h>

// ─────────────────────────────────────────────────────────────────────────────
//  ComponentApplicator
//  Schreibt genau ein Component auf eine Entity.
//
//  WICHTIG – Thread-Aufteilung: Der Applicator wird im Lade-Worker GEBAUT
//  (alle Werte sind per Capture eingefangen) und erst im Update-Thread
//  AUSGEFÜHRT (EntityLoader::commitToWorld). flecs wird damit nie aus einem
//  Worker-Thread heraus angefasst. Alles, was zwingend im Update-Thread
//  passieren muss (z.B. TextureManager::getBaseLayerFromHandle), gehört in
//  den Applicator-Body — nicht in den Parser.
// ─────────────────────────────────────────────────────────────────────────────
using ComponentApplicator = std::function<void(flecs::entity)>;


// ─────────────────────────────────────────────────────────────────────────────
//  EntityResources  –  Ergebnis eines Ladevorgangs
//  Kein Component-Katalog mehr, sondern eine Liste fertiger Applikatoren.
//  Ein neues Component braucht hier deshalb KEINE Änderung; es wird nur in
//  ComponentBindings registriert (siehe resources/ComponentRegistry.h).
// ─────────────────────────────────────────────────────────────────────────────
struct EntityResources {
    std::vector<ComponentApplicator> components;

    // Clip-Name → Sounddatei. Kein Component: Audio kann im Worker nicht
    // geladen werden, das löst commitToWorld auf.
    std::unordered_map<std::string, std::string> animationSoundPaths;

    // Schreibt alle geparsten Components auf die Entity (Update-Thread).
    void applyToWorld(flecs::entity entity) const {
        for (const ComponentApplicator& apply : components)
            apply(entity);
    }
};
