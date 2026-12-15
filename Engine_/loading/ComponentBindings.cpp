#include "loading/ComponentBindings.h"

#include "loading/ComponentRegistry.h"
#include "loading/ValueParsers.h"
#include "resources/EcsComponents.h"
#include "resources/TexturLibary/TextureManager.h"
#include "loading/LoadTypes.h"   // ParsedCollider, addColliderTypeTags

// ─────────────────────────────────────────────────────────────────────────────
//  Alle Engine-Components in Anwendungsreihenfolge.
//
//  Zwei Stile, bewusst gemischt:
//   • bind<T>(...).field(...)  für gewöhnliche Daten-Structs — deklarativ.
//   • add<T...>(..., lambda)   wo übersetzt werden muss (Name → Handle,
//                              String → Enum, Listen, Child-Entities) oder wo
//                              ein Teil erst im Update-Thread laufen darf.
//
//  Merke: Der Lambda-Body läuft im Lade-Worker, der zurückgegebene Applicator
//  im Update-Thread. Alles, was flecs oder den TextureManager anfasst, gehört
//  in den Applicator.
// ─────────────────────────────────────────────────────────────────────────────

void ComponentBindings::registerAll(flecs::world& world) {
    ComponentRegistry::reset();

    // ── Transform ────────────────────────────────────────────────────────────
    // Skalierung wird auf eine eventuell schon vorhandene Transformation
    // multipliziert, nicht gesetzt — deshalb ein Applicator statt .field().
    // Läuft immer: jede geladene Entity braucht eine Transformation.
    ComponentRegistry::add<ecs::Transformation>(world, "transform",
        [](const BindingContext& ctx, EntityResources& out) {
            const glm::vec3 scale = ScaleParser(ctx.reader).parse();
            out.components.push_back([scale](flecs::entity e) {
                if (!e.has<ecs::Transformation>())
                    e.set<ecs::Transformation>(ecs::Transformation{});
                e.get_mut<ecs::Transformation>().scale *= scale;
            });
        });

    // ── Shader ───────────────────────────────────────────────────────────────
    // Ohne "shader"-Key bleibt es bei ShaderType::NONE; das Component wird
    // trotzdem gesetzt, weil der Renderer es voraussetzt.
    ComponentRegistry::add<ecs::ShaderId>(world, "shader",
        [](const BindingContext& ctx, EntityResources& out) {
            const ShaderType shader = ShaderParser(ctx.reader).parse();
            out.components.push_back([shader](flecs::entity e) {
                e.set<ecs::ShaderId>({shader});
            });
        });

    // ── Farbe ────────────────────────────────────────────────────────────────
    // "#RRGGBBAA" → vec4, Default Weiß. Immer gesetzt (Renderer-Voraussetzung).
    ComponentRegistry::add<ecs::Color>(world, "color",
        [](const BindingContext& ctx, EntityResources& out) {
            const glm::vec4 color = MaterialParser(ctx.reader).parseColor();
            out.components.push_back([color](flecs::entity e) {
                e.set<ecs::Color>({color});
            });
        });

    // ── Mesh ─────────────────────────────────────────────────────────────────
    // Mesh-Name → Handle über die MeshLibrary. MeshHandle ist ein uint32_t-Alias,
    // deshalb kein Vorab-world.component<>() (das ist ein flecs-Primitivtyp).
    ComponentRegistry::add<>(world, "mesh",
        [](const BindingContext& ctx, EntityResources& out) {
            const MeshHandle mesh = MeshParser(ctx.reader).parse();
            out.components.push_back([mesh](flecs::entity e) {
                e.set<MeshHandle>(mesh);
            });
        });

    // Importierter glTF-Charakter: CPU-Import im Lade-Worker, GPU-Upload im
    // Renderthread. Die Animationseinstellungen selbst bleiben am ECS-Objekt.
    ComponentRegistry::add<ecs::ModelComponent, ecs::SkeletalAnimationComponent,
                           ecs::SkeletalClipLibrary>(world, "model",
        [](const BindingContext& ctx, EntityResources& out) {
            const ModelHandle model = ModelParser(ctx.reader).parse();
            const SkeletalAnimationParser animParser(ctx.reader);
            const ecs::SkeletalAnimationComponent animation = animParser.parse();
            // Die ganze Zustandstabelle des Animationsblatts. Ohne sie kaeme
            // das Zustandssystem nicht an die Clipnamen und muesste sie
            // wieder hartkodieren.
            ecs::SkeletalClipLibrary clips = animParser.parseLibrary(ctx.map);
            out.components.push_back(
                [model, animation, clips = std::move(clips)](flecs::entity e) {
                    e.set<ecs::ModelComponent>({model});
                    e.set<ecs::SkeletalAnimationComponent>(animation);
                    if (!clips.clips.empty())
                        e.set<ecs::SkeletalClipLibrary>(clips);
                    // Pose-Component gleich mitanlegen. Sie zur Laufzeit per
                    // set() anzulegen wuerde die Entity in eine andere
                    // flecs-Tabelle schieben und die Component-Referenzen der
                    // laufenden System-Iteration entwerten.
                    e.set<ecs::SkeletalPose>({});
                });
        });

    // Fuss-IK (Beine an das Gelaende anpassen).
    ComponentRegistry::add<ecs::FootIk>(world, "foot_ik",
        [](const BindingContext& ctx, EntityResources& out) {
            auto ik = FootIkParser(ctx.reader).parse();
            if (!ik) return;
            out.components.push_back([ik = *ik](flecs::entity e) {
                e.set<ecs::FootIk>(ik);
            });
        });

    // Layer und Gelenkmasken des Animationsblatts (getrennte Koerperteile).
    ComponentRegistry::add<ecs::AnimationLayers>(world, "animation_layers",
        [](const BindingContext& ctx, EntityResources& out) {
            ecs::AnimationLayers layers =
                AnimationLayersParser(ctx.reader).parse(ctx.map);
            if (layers.layers.empty() && layers.masks.empty()) return;
            out.components.push_back([layers = std::move(layers)](flecs::entity e) {
                e.set<ecs::AnimationLayers>(layers);
            });
        });

    // ── Gruppe / Name ────────────────────────────────────────────────────────
    // Leere Strings gelten als "nicht gesetzt" (siehe readInto), es entsteht
    // also kein Component für "group": "".
    ComponentRegistry::bind<ecs::Group>(world, "group")
        .scalar(&ecs::Group::value);

    ComponentRegistry::bind<ecs::NameTag>(world, "name")
        .scalar(&ecs::NameTag::name);

    // ── Animation ────────────────────────────────────────────────────────────
    // Clips stehen als "animation.<clip>.<feld>" in der geflachten Map, der
    // Parser scannt sie deshalb selbst. Die Sound-Pfade sind kein Component:
    // Audio wird erst in commitToWorld geladen.
    ComponentRegistry::add<ecs::AnimationSet>(world, "animation",
        [](const BindingContext& ctx, EntityResources& out) {
            AnimationParseResult anim = AnimationParser(ctx.reader).parse(ctx.map);
            if (!anim.soundPaths.empty())
                out.animationSoundPaths = std::move(anim.soundPaths);
            if (anim.animationSet.clips.empty())
                return;
            out.components.push_back(
                [set = std::move(anim.animationSet)](flecs::entity e) {
                    e.set<ecs::AnimationSet>(set);
                });
        });

    // ── Rigidbody ────────────────────────────────────────────────────────────
    // Deklarativ; "static" ist kein Member, sondern ein Schalter, den finalize
    // auswertet. invMass muss aus mass abgeleitet werden, sonst gilt der Körper
    // fälschlich als statisch.
    ComponentRegistry::bind<ecs::Rigidbody>(world, "rigidbody")
        .trigger("static")
        .field("mass",          &ecs::Rigidbody::mass)
        .field("useGravity",    &ecs::Rigidbody::useGravity)
        .field("linearDamping", &ecs::Rigidbody::linearDamping)
        .finalize([](const StyleValueReader& reader, ecs::Rigidbody& rb) {
            if (reader.readBool("rigidbody.static").value_or(false)) {
                rb.setMass(0.0f);      // invMass = 0 ⇒ unbeweglich
                rb.useGravity = false;
            } else {
                rb.setMass(rb.mass);
            }
        });

    // ── Collider ─────────────────────────────────────────────────────────────
    // Eine Liste: der erste Collider liegt am Entity selbst, jeder weitere als
    // Child-Entity. Dazu je Typ ein (coll::Type, coll::<Tag>)-Pair.
    ComponentRegistry::add<Collider>(world, "collision",
        [](const BindingContext& ctx, EntityResources& out) {
            std::vector<ParsedCollider> colliders =
                CollisionResourceParser(ctx.reader).parse();
            if (colliders.empty())
                return;
            out.components.push_back(
                [colliders = std::move(colliders)](flecs::entity e) {
                    for (std::size_t i = 0; i < colliders.size(); ++i) {
                        const ParsedCollider& pc = colliders[i];
                        const Collider col{pc.size, pc.offset, pc.layer, pc.mask};
                        if (i == 0) {
                            e.set<Collider>(col);
                            addColliderTypeTags(e, pc.types);
                        } else {
                            // Kein eigener Transform: die Weltposition kommt vom
                            // Parent, Collider.offset positioniert lokal.
                            flecs::entity child = e.world().entity().child_of(e);
                            child.set<Collider>(col);
                            addColliderTypeTags(child, pc.types);
                        }
                    }
                });
        });

    // ── Texturen ─────────────────────────────────────────────────────────────
    // Multi-Textur hat Vorrang vor der Einzeltextur. Die Ladeanforderung geht
    // im Worker an den TextureManager, aber der Base-Layer steht erst nach dem
    // GL-Upload fest — getBaseLayerFromHandle läuft deshalb im Applicator.
    ComponentRegistry::add<ecs::TextureComponent,
                           ecs::MultiTextureComponent,
                           ecs::UseTexture>(world, "textures",
        [](const BindingContext& ctx, EntityResources& out) {
            const bool     useTexture = ctx.reader.readBool("useTexture").value_or(false);
            const TextureParser parser{ctx.reader};

            if (auto multi = parser.parseMulti()) {
                if (!useTexture || multi->count <= 0)
                    return;
                out.components.push_back([mt = *multi](flecs::entity e) {
                    ecs::MultiTextureComponent resolved = mt;
                    for (int i = 0; i < resolved.count; ++i)
                        resolved.baseLayers[i] =
                            TextureManager::getBaseLayerFromHandle(resolved.handles[i]);
                    e.set<ecs::MultiTextureComponent>(resolved);
                    e.set<ecs::UseTexture>({true});
                });
                return;
            }

            // Auch ohne useTexture geparst: eine fehlerhafte Texturangabe soll
            // beim Laden auffallen, nicht erst beim Einschalten.
            const TextureHandle handle = parser.parse();
            if (!useTexture)
                return;
            out.components.push_back([handle](flecs::entity e) {
                ecs::TextureComponent tex{};
                tex.handle          = handle;
                tex.baseLayer       = TextureManager::getBaseLayerFromHandle(handle);
                tex.layerFromBase   = 0;
                tex.frameCountTotal = 0;
                e.set<ecs::TextureComponent>(tex);
                e.set<ecs::UseTexture>({true});
            });
        });

    // ── Stats ────────────────────────────────────────────────────────────────
    ComponentRegistry::bind<ecs::Health>(world, "health")
        .scalar(&ecs::Health::value);
}
