#pragma once
#include <flecs.h>

// ─────────────────────────────────────────────────────────────────────────────
//  ComponentBindings  –  die EINE Stelle, an der JSON-Keys auf Components
//  treffen. Ein neues Component bedeutet: hier eine Zeile ergänzen. Loader,
//  EntityResources und commitToWorld bleiben unangetastet.
//
//  Wird aus WorldBase::setUpWorld() gerufen, also vor dem ersten Ladevorgang.
//  Spielcode darf danach eigene Bindings anmelden, solange noch nichts geladen
//  wurde (siehe Thread-Regel in ComponentRegistry.h).
// ─────────────────────────────────────────────────────────────────────────────
class ComponentBindings {
public:
    // Registriert alle Engine-Components. Idempotent: setzt die Registry
    // vorher zurück, damit ein Neuaufbau der Welt nichts doppelt anmeldet.
    static void registerAll(flecs::world& world);
};
