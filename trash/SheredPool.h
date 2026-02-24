/*
#pragma once

#include <vector>
#include <unordered_map>
#include <cstdint>
#include <limits>
#include <functional>
#include <utility>

namespace ecs {

using Handle = uint32_t;
static constexpr Handle kInvalidHandle = std::numeric_limits<Handle>::max();

/**
 * SharedPool<T>
 * - Speichert jeden Wert T genau einmal, vergibt Handle (Index)
 * - acquire(value): findet/legt an, erhöht Refcount
 * - release(handle): senkt Refcount, bei 0 -> Swap-&-Pop löschen
 * - get(handle): Zugriff auf Wert (Achtung: Instabilität von Referenzen wegen Swap-&-Pop)
 *
 * Voraussetzungen:
 * - std::hash<T> und operator== für T (oder eigene Hasher/Equal angeben)
 * - Für GPU-Ressourcen: üblicherweise "Key"-Structs deduplizieren, nicht die GL-Objekte direkt
 * /
template <typename T, typename Hasher = std::hash<T>, typename Equal = std::equal_to<T>>
class SharedPool {
public:
    Handle acquire(const T& value) {
        auto it = valueToHandle.find(value);
        if (it != valueToHandle.end()) {
            const Handle handle = it->second;
            ++referenceCounts[handle];
            return handle;
        }
        const Handle newHandle = static_cast<Handle>(uniqueValues.size());
        uniqueValues.push_back(value);
        referenceCounts.push_back(1);
        valueToHandle.emplace(uniqueValues.back(), newHandle);
        return newHandle;
    }

    // Shape aus dem Handle holen

    Handle acquire(T&& value) {
        auto it = valueToHandle.find(value);
        if (it != valueToHandle.end()) {
            const Handle handle = it->second;
            ++referenceCounts[handle];
            return handle;
        }
        const Handle newHandle = static_cast<Handle>(uniqueValues.size());
        uniqueValues.push_back(std::move(value));
        referenceCounts.push_back(1);
        valueToHandle.emplace(uniqueValues.back(), newHandle);
        return newHandle;
    }

    // Existenzcheck per Handle (optional, nützlich für Lesbarkeit)
    bool has(Handle handle) const noexcept {
        return handle != kInvalidHandle && handle < uniqueValues.size();
    }

    // try_get per Handle: liefert Pointer oder nullptr
    T* try_get(Handle handle) noexcept {
        return has(handle) ? &uniqueValues[handle] : nullptr;
    }

    const T* try_get(Handle handle) const noexcept {
        return has(handle) ? &uniqueValues[handle] : nullptr;
    }

    void release(Handle handle) {
        if (handle == kInvalidHandle || handle >= uniqueValues.size()) return;
        uint32_t& rc = referenceCounts[handle];
        if (rc == 0) return;          // schon frei
        if (--rc > 0) return;         // noch in Benutzung

        const Handle last = static_cast<Handle>(uniqueValues.size() - 1);
        if (handle != last) {
            // 1) Mapping des zu löschenden Werts entfernen
            valueToHandle.erase(uniqueValues[handle]);

            // 2) Swap-&-Pop: tausche mit letztem Element
            std::swap(uniqueValues[handle], uniqueValues[last]);
            std::swap(referenceCounts[handle], referenceCounts[last]);

            // 3) Mapping des verschobenen Werts aktualisieren
            valueToHandle[uniqueValues[handle]] = handle;
        } else {
            // zu löschender ist schon letzter
            valueToHandle.erase(uniqueValues[last]);
        }

        // 4) Pop back
        uniqueValues.pop_back();
        referenceCounts.pop_back();
    }

    const T& get(Handle handle) const {
        return uniqueValues[handle]; // bewusst kein Bound-Check im Release-Build
    }





    uint32_t refcount(Handle handle) const { return referenceCounts[handle]; }
    size_t   size()                 const { return uniqueValues.size(); }
    bool     empty()                const { return uniqueValues.empty(); }

private:
    std::vector<T>        uniqueValues;    // dichte Werte
    std::vector<uint32_t> referenceCounts; // paralleler Refcount
    std::unordered_map<T, Handle, Hasher, Equal> valueToHandle; // Wert -> Handle
};

} // namespace Ecs
*/