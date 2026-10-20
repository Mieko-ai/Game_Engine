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

## Skelettmodelle

Ein Entity-JSON kann ein glTF-2.0-Modell und ein Animationsblatt angeben:

```json
{
  "model": "../../models/character.gltf",
  "animation": "assets/MiekoEngine/animation/entity/robot_skeletal.json"
}
```

Das Animationsblatt verwendet `default` als Schlüssel in `skeletal_clips`. Das
Feld `clip` darin muss exakt dem Animationsnamen im glTF entsprechen; `speed`
und `loop` steuern die Wiedergabe.

Der Modellpfad ist relativ zur Entity-Datei; Pfade unter `assets/` bleiben relativ
zum Projektverzeichnis. Der Importer liest `.gltf`-JSON mit externen `.bin`- und
Bilddateien. Unterstützt werden Triangle-Primitives, ein Satz aus vier
Gelenkeinflusswerten (`JOINTS_0`/`WEIGHTS_0`), Base-Color-Materialien und
LINEAR-/STEP-Animationskanäle für Translation, Rotation und Scale. GLB, eingebettete
`data:`-Dateien, Sparse Accessors, Morph-Targets und CUBICSPLINE sind noch nicht
implementiert.

Bei Materialien werden glTF `alphaMode` (`OPAQUE`, `MASK`, `BLEND`), `alphaCutoff`
und `doubleSided` berücksichtigt. Transparente `BLEND`-Teile werden einzeln und
tiefensortiert nach den opaken Modellteilen gezeichnet. glTF definiert keine
standardisierte Outline-Materialoption. Outline-Shells können mit
`materials[i].extras.miekoEngine.outline: true` markiert werden; zusätzlich wird
der Materialname `OH_Outline_Material` bzw. das Suffix `_Outline_Material`
als Konvention erkannt. Solche Shell-Meshes werden vor den Farbflächen ohne
Tiefenschreiben gezeichnet; die eigentlichen Materialflächen überdecken den
inneren Shell-Bereich. `KHR_materials_unlit` braucht keinen separaten Schalter,
weil der aktuelle Entity-Fragmentshader Base-Color-Texturen bereits ohne
Beleuchtungsberechnung ausgibt.

Die Lade-Worker importieren CPU-Daten. `ModelLibrary::handleModelLoadRequests()`
lädt die Meshes mit OpenGL auf dem Renderthread. Das Update-System wertet Clipzeit
und Pose aus und schreibt sowohl Skin-Matrixpalette als auch animierte
Node-Matrizen in den `RenderSnapshot`; der `SKINNED_ENTITY_SHADER` führt die
Transformationen auf der GPU aus. So bewegen sich auch ungeskinnte Meshes unter
animierten Knoten, etwa Haarsträhnen oder Accessoires.

glTF-Basisfarbtexturen werden ohne vertikales Spiegeln geladen und im sRGB-Format
gespeichert. Die Filter- und Wrap-Modi aus den glTF-Samplern werden ebenfalls
übernommen; Sprite-Sheets behalten dagegen ihre bisherige vertikale Spiegelung
und Nearest/Clamp-Einstellungen. Matrix-Transforms von glTF-Knoten bleiben exakt
erhalten, damit Scherungen in Rig-Hierarchien nicht durch eine TRS-Zerlegung
verloren gehen.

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
