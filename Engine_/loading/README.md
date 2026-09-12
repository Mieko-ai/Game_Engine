# Engine_/loading — Assets laden

Alles, was aus einer Datei auf der Platte ein Entity in der flecs-Welt macht,
liegt in diesem Ordner. Die Kette von oben nach unten:

| Datei | Rolle |
|---|---|
| **CreateEntity** | **Einstieg für Spielcode.** `CreateEntity::load(world, "…/player.json", pos, name)` |
| **Loaderloop** | Worker-Pool. Nimmt `LoadRequest`, gibt `LoadResult` zurück (Entities serialisiert, Chunk-Meshing parallel) |
| **EntityLoader** | Thread-Brücke: `prepareComponents()` im Worker, `commitToWorld()` im Update-Thread |
| **AssetLoader** | **Einstieg für Dateien.** JSON/Scene-Datei → flache Key-Wert-Map → Ladeergebnis |
| **ComponentRegistry** | Die Maschinerie: JSON-Key ⇄ flecs-Component |
| **ComponentBindings** | **Hier neue Components eintragen.** Die einzige Stelle, die du dafür anfasst |
| ValueParsers | Einzelparser für Werte, die Übersetzung brauchen (Mesh-Name → Handle, Collider-Listen, Animation) |
| ValueReader | Typsicherer Zugriff auf die Key-Wert-Map, String→Enum-Umwandlung |
| LoadTypes | `LoadRequest`, `LoadResult`, `ParsedCollider`, Chunk-Requests |
| ComponentApplicator | `EntityResources` — das Ladeergebnis als Liste von Applikatoren |
| ResourceData | `SceneResources`, `EntityDescription`, `TextureResource` |

## Ein neues Component hinzufügen

Nur `ComponentBindings.cpp`, eine Zeile. Deklarativ:

```cpp
ComponentRegistry::bind<ecs::Mana>(world, "mana")
    .field("value", &ecs::Mana::value)
    .field("regen", &ecs::Mana::regen);
```

Oder mit eigenem Parser, wenn übersetzt werden muss:

```cpp
ComponentRegistry::add<ecs::Aura>(world, "aura",
    [](const BindingContext& ctx, EntityResources& out) {
        if (auto name = ctx.reader.readString("aura.effect"))
            out.components.push_back([id = EffectLib::request(*name)](flecs::entity e) {
                e.set<ecs::Aura>({id});
            });
    });
```

## Zwei Regeln

1. **Threads:** Der Parser läuft im Lade-Worker, der `ComponentApplicator` im
   Update-Thread. Alles, was flecs oder GL-Zustand anfasst (z.B.
   `TextureManager::getBaseLayerFromHandle`), gehört in den Applicator.
2. **Zeitpunkt:** Bindings werden in `ComponentBindings::registerAll()` beim
   Weltaufbau angemeldet. Ab dem ersten Ladevorgang ist die Registry versiegelt
   und späteres Registrieren wirft — sonst würden die Worker eine Liste lesen,
   die sich noch ändert.
