#pragma once
#include <atomic>
#include <functional>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include <flecs.h>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>
#include <magic_enum.hpp>

#include "core/StyleParser.h"          // StyleMap
#include "loading/ComponentApplicator.h"
#include "loading/ValueReader.h"         // StyleValueReader

// ─────────────────────────────────────────────────────────────────────────────
//  ComponentRegistry  –  JSON-Key ⇄ flecs-Component
//
//  Ein neues Component wird an EINER Stelle registriert (ComponentBindings.cpp);
//  Loader, EntityResources und commitToWorld bleiben unangetastet.
//
//  Zwei Wege:
//
//   (A) Freier Parser — voller Zugriff, für alles was Übersetzung braucht
//       (Namen → Handles, Strings → Enums, Listen, Child-Entities):
//
//         ComponentRegistry::add<ecs::Health>(world, "health",
//             [](const BindingContext& ctx, EntityResources& out) {
//                 if (auto v = ctx.reader.readNumeric("health"))
//                     out.components.push_back([hp = *v](flecs::entity e) {
//                         e.set<ecs::Health>({hp});
//                     });
//             });
//
//   (B) Deklarative Feldbindung — für gewöhnliche Daten-Structs:
//
//         ComponentRegistry::bind<ecs::Rigidbody>(world, "rigidbody")
//             .field("mass",       &ecs::Rigidbody::mass)
//             .field("useGravity", &ecs::Rigidbody::useGravity);
//
//       Feld-Keys sind "<prefix>.<name>", scalar() liest "<prefix>" selbst.
//       Das Component wird nur gesetzt, wenn mindestens ein Key in der JSON
//       vorkommt — always() erzwingt es auch ohne.
//
//  Reihenfolge: Bindings werden in Registrierungsreihenfolge geparst und
//  angewendet — was auf ein früheres Component aufbaut, wird später registriert.
//
//  Thread-Regel: Registrieren passiert einmalig beim Weltaufbau (Update-Thread).
//  Ab dem ersten parse() ist die Registry versiegelt; späteres Registrieren
//  wirft, statt ein Data Race mit den Lade-Workern zu riskieren.
// ─────────────────────────────────────────────────────────────────────────────

// Was ein Binding-Parser zu lesen bekommt: die flache Key-Wert-Map der
// JSON-Datei plus einen typsicheren Reader darüber.
struct BindingContext {
    const StyleMap&         map;
    const StyleValueReader& reader;
};


namespace registry_detail {

// Liest einen einzelnen Wert aus der StyleMap in ein Struct-Member.
// Rückgabe: true, wenn die JSON den Wert tatsächlich enthielt.
template <class M>
bool readInto(const StyleValueReader& reader, const std::string& key, M& out) {
    if constexpr (std::is_same_v<M, bool>) {
        if (auto v = reader.readBool(key)) { out = *v; return true; }
    }
    else if constexpr (std::is_same_v<M, std::string>) {
        // Leerer String gilt als "nicht gesetzt" — so bleiben Group/NameTag bei
        // "group": "" aus, statt ein leeres Component anzulegen.
        if (auto v = reader.readString(key)) { if (!v->empty()) { out = *v; return true; } }
    }
    else if constexpr (std::is_enum_v<M>) {
        if (auto v = reader.readString(key))
            if (auto e = magic_enum::enum_cast<M>(*v)) { out = *e; return true; }
    }
    else if constexpr (std::is_arithmetic_v<M>) {
        if (auto v = reader.readNumeric(key)) { out = static_cast<M>(*v); return true; }
    }
    else if constexpr (std::is_same_v<M, glm::vec2> || std::is_same_v<M, glm::vec3>) {
        bool found = false;
        // Skalar vor Komponenten: "scale": 2 setzt alle Achsen, "scale.x" verfeinert.
        if (auto uniform = reader.readNumeric(key))      { out = M(*uniform); found = true; }
        if (auto x = reader.readNumeric(key + ".x"))     { out.x = *x;        found = true; }
        if (auto y = reader.readNumeric(key + ".y"))     { out.y = *y;        found = true; }
        if constexpr (std::is_same_v<M, glm::vec3>)
            if (auto z = reader.readNumeric(key + ".z")) { out.z = *z;        found = true; }
        return found;
    }
    else if constexpr (std::is_same_v<M, glm::vec4>) {
        // vec4 = Farbe, z.B. "#RRGGBBAA". readColor liefert auch ohne Key Weiß,
        // deshalb zuerst auf Existenz prüfen.
        if (reader.exists(key))
            if (auto c = reader.readColor(key)) { out = *c; return true; }
    }
    else {
        static_assert(sizeof(M) == 0,
            "ComponentRegistry: Member-Typ wird von .field() nicht unterstuetzt - "
            "nimm ComponentRegistry::add() mit eigenem Parser.");
    }
    return false;
}

} // namespace registry_detail


class ComponentRegistry {
public:
    // Ein Binding liest die JSON und hängt Applikatoren an out an.
    using ParseFn = std::function<void(const BindingContext& ctx, EntityResources& out)>;

    template <class T> class FieldBinder;

    // ── (A) freier Parser ────────────────────────────────────────────────────
    // Alle Component-Typen, die das Binding setzt, als Template-Parameter
    // angeben: sie werden vorab bei flecs registriert (stabile IDs und Namen im
    // Explorer, keine Lazy-Registrierung mitten im Commit).
    template <class... Ts>
    static void add(flecs::world& world, std::string jsonName, ParseFn parse) {
        (world.component<Ts>(), ...);
        addRaw(std::move(jsonName), std::move(parse));
    }

    // ── (B) deklarative Feldbindung ──────────────────────────────────────────
    template <class T>
    static FieldBinder<T> bind(flecs::world& world, std::string jsonPrefix) {
        world.component<T>();
        return FieldBinder<T>(std::move(jsonPrefix));
    }

    // ── Loader-Seite (Worker-Thread) ─────────────────────────────────────────
    // Lässt alle Bindings über eine geflachte JSON-Map laufen.
    static EntityResources parse(const StyleMap& map);

    // Leert die Registry (Neuaufbau der Welt) und bricht die Versiegelung.
    static void reset();

    static std::size_t size();

private:
    struct Binding {
        std::string name;
        ParseFn     parse;
    };

    static void addRaw(std::string name, ParseFn parse);
    static std::vector<Binding>& bindings();

    // Verschachtelte Klassen dürfen auf private Member der Hülle zugreifen,
    // FieldBinder::commit() ruft addRaw() also direkt.
    static std::atomic_bool s_sealed;
};


// ─────────────────────────────────────────────────────────────────────────────
//  FieldBinder  –  sammelt Feldbindungen und trägt das Binding beim Verlassen
//  des Ausdrucks ein (RAII, damit kein abschließender Aufruf vergessen wird).
// ─────────────────────────────────────────────────────────────────────────────
template <class T>
class ComponentRegistry::FieldBinder {
public:
    explicit FieldBinder(std::string jsonPrefix)
        : m_prefix(std::move(jsonPrefix)) {}

    ~FieldBinder() { commit(); }

    FieldBinder(const FieldBinder&)            = delete;
    FieldBinder& operator=(const FieldBinder&) = delete;

    // JSON-Key "<prefix>.<name>" auf ein Member.
    template <class M>
    FieldBinder& field(const std::string& name, M T::*member) {
        return key(m_prefix.empty() ? name : m_prefix + "." + name, member);
    }

    // Der Wert steht direkt unter "<prefix>", z.B. "health": 3.
    template <class M>
    FieldBinder& scalar(M T::*member) { return key(m_prefix, member); }

    // Absoluter Key, unabhängig vom Präfix.
    template <class M>
    FieldBinder& key(std::string fullKey, M T::*member) {
        m_setters.push_back(
            [k = std::move(fullKey), member](const StyleValueReader& reader, T& out) {
                return registry_detail::readInto(reader, k, out.*member);
            });
        return *this;
    }

    // Key, dessen bloße Anwesenheit das Component auslöst, ohne selbst ein
    // Member zu füllen — für Steuerflags, die erst finalize() auswertet
    // (z.B. "rigidbody.static").
    FieldBinder& trigger(const std::string& name) {
        std::string fullKey = m_prefix.empty() ? name : m_prefix + "." + name;
        m_setters.push_back(
            [k = std::move(fullKey)](const StyleValueReader& reader, T&) {
                return reader.exists(k);
            });
        return *this;
    }

    // Component auch setzen, wenn die JSON keinen einzigen Key liefert
    // (die Struct-Defaults gelten dann).
    FieldBinder& always() { m_always = true; return *this; }

    // Nachbearbeitung, nachdem alle Felder gelesen sind (abgeleitete Werte).
    FieldBinder& finalize(std::function<void(const StyleValueReader&, T&)> fn) {
        m_finalize = std::move(fn);
        return *this;
    }

private:
    using Setter = std::function<bool(const StyleValueReader&, T&)>;

    void commit() {
        if (m_setters.empty() && !m_finalize) return;
        ComponentRegistry::addRaw(
            m_prefix,
            [setters  = std::move(m_setters),
             finalize = std::move(m_finalize),
             always   = m_always](const BindingContext& ctx, EntityResources& out) {
                T value{};
                bool found = false;
                for (const Setter& set : setters)
                    found |= set(ctx.reader, value);
                if (!found && !always) return;
                if (finalize) finalize(ctx.reader, value);
                out.components.push_back(
                    [v = std::move(value)](flecs::entity e) { e.set<T>(v); });
            });
        m_setters.clear();
        m_finalize = nullptr;
    }

    std::string         m_prefix;
    std::vector<Setter> m_setters;
    std::function<void(const StyleValueReader&, T&)> m_finalize;
    bool                m_always = false;
};
