#pragma once
#include <vector>
#include <cassert>
#include <iostream>
#include <ostream>
#include <utility>   // std::move, std::swap
#include <type_traits>


namespace ecs {
    /**
     * SparseSet<T>
     * - Dichtes Speicherlayout der Komponenten (cache-freundlich)
     * - O(1) has/insert/get/remove (amortisiert), Entfernen per Swap-&-Pop
     * - Kein Stable-Iterator / keine Stable-Pointer (wegen Swap-&-Pop)
     *
     * Hinweise:
     * - Entity ist hier ein einfacher Index (kein Generation-Counter).
     * - Wenn du generational IDs nutzt, brauchst du ein Mapping Entity->Index.
     */
    template<typename T>
    class SparseSet {
    public:
        // --- Abfragen ---

        bool has(Entity entityId) const noexcept {
            return entityId < sparseIndexByEntity.size()
                   && sparseIndexByEntity[entityId] != kInvalidEntity
                   && denseEntities[sparseIndexByEntity[entityId]] == entityId
                   && !isInactive(entityId);
        }

        // Deaktiviert/aktiviert eine Komponente ohne sie zu löschen.
        // has() gibt false zurück solange die Entity inaktiv ist.
        // get()/try_get() funktionieren weiterhin.
        void setActive(Entity entityId, bool active) {
            if (entityId >= inactiveEntities.size()) {
                inactiveEntities.resize(static_cast<size_t>(entityId) + 1u, false);
            }
            inactiveEntities[entityId] = !active;
        }

        bool isActive(Entity entityId) const noexcept {
            return !isInactive(entityId);
        }

        size_t size() const noexcept { return denseEntities.size(); }
        bool empty() const noexcept { return denseEntities.empty(); }

        T &get(Entity entityId) {
            uint32_t denseIndex = index_for(entityId);
            if (denseIndex == kInvalidEntity) {
                std::cerr << "SparseSet::get(): Komponente fehlt - Type: " << typeid(T).name() << std::endl;
                assert(false);
            }
            return denseComponents[denseIndex];
        }

        T get(Entity entityId) const {
            uint32_t denseIndex = index_for(entityId);
            assert(denseIndex != kInvalidEntity && "SparseSet::get(): Komponente fehlt");
            return denseComponents[denseIndex];
        }

        // -------- try_get: nie assert, gibt nullptr bei Fehlensfälle --------
        T *try_get(Entity entityId, std::string_view componentName, bool logIfMissing = true) noexcept {
            uint32_t denseIndex = index_for(entityId);
            if (denseIndex == kInvalidEntity) {
                if (logIfMissing) {
                    std::cerr << "SparseSet::try_get(): Entity " << entityId
                            << " hat Komponente '" << componentName <<
                            "' nicht.\n(Anmerkung, mit !component.has(entity) testen)";
                }
                return nullptr;
            }
            return &denseComponents[denseIndex];
        }

        const T *try_get(Entity entityId, std::string_view componentName, bool logIfMissing = true) const noexcept {
            uint32_t denseIndex = index_for(entityId);
            if (denseIndex == kInvalidEntity) {
                if (logIfMissing) {
                    std::cerr << "SparseSet::try_get(): Entity " << entityId
                            << " hat Komponente '" << componentName << "' nicht.\n";
                }
                return nullptr;
            }
            return &denseComponents[denseIndex];
        }

        // --- Einfügen ---
        bool insert(Entity entityId, const T &component) {
            if (existsPhysically(entityId)) return false; // auch disabled → kein Duplikat
            ensure_sparse_capacity(entityId);
            const uint32_t denseIndex = static_cast<uint32_t>(denseEntities.size());
            denseEntities.push_back(entityId);
            denseComponents.push_back(component);
            sparseIndexByEntity[entityId] = denseIndex;
            return true;
        }

        bool insert(Entity entityId, T &&component) {
            if (existsPhysically(entityId)) return false; // auch disabled → kein Duplikat
            ensure_sparse_capacity(entityId);
            const uint32_t denseIndex = static_cast<uint32_t>(denseEntities.size());
            denseEntities.push_back(entityId);
            denseComponents.push_back(std::move(component));
            sparseIndexByEntity[entityId] = denseIndex;
            return true;
        }

        bool insert_or_assign(Entity entityId, const T &component) {
            if (existsPhysically(entityId)) {
                denseComponents[sparseIndexByEntity[entityId]] = component;
                setActive(entityId, true); // disabled → reaktivieren
                return false; // überschrieben
            }
            return insert(entityId, component);
        }

        bool insert_or_assign(Entity entityId, T &&component) {
            if (existsPhysically(entityId)) {
                denseComponents[sparseIndexByEntity[entityId]] = std::move(component);
                setActive(entityId, true); // disabled → reaktivieren
                return false; // überschrieben
            }
            return insert(entityId, std::move(component));
        }

        void duplicate(Entity Insert_entityId, Entity duplicateOf) {
            if (!has(duplicateOf)) return;
            insert(Insert_entityId, get(duplicateOf));
        }

        template<typename... Args>
        bool emplace(Entity entityId, Args &&... args) {
            if (existsPhysically(entityId)) return false;
            ensure_sparse_capacity(entityId);
            const uint32_t denseIndex = static_cast<uint32_t>(denseEntities.size());
            denseEntities.push_back(entityId);
            denseComponents.emplace_back(std::forward<Args>(args)...);
            sparseIndexByEntity[entityId] = denseIndex;
            return true;
        }

        // --- Entfernen ---
        bool remove(Entity entityId) {
            if (!existsPhysically(entityId)) return false; // has() würde inaktive Entities überspringen → existsPhysically nutzen
            const uint32_t indexToRemove = sparseIndexByEntity[entityId];
            const uint32_t lastIndex = static_cast<uint32_t>(denseEntities.size() - 1);

            if (indexToRemove != lastIndex) {
                // Tausche zu löschendes Element mit letztem, um Lücke zu vermeiden
                Entity movedEntity = denseEntities[lastIndex];

                std::swap(denseEntities[indexToRemove], denseEntities[lastIndex]);
                std::swap(denseComponents[indexToRemove], denseComponents[lastIndex]);

                // Update Sparse-Mapping für das verschobene Entity
                sparseIndexByEntity[movedEntity] = indexToRemove;
            }

            // Entferne letztes Element (nun die alte Position des zu löschenden)
            denseEntities.pop_back();
            denseComponents.pop_back();

            // Markiere Entity als nicht vorhanden
            sparseIndexByEntity[entityId] = kInvalidEntity;
            if (entityId < inactiveEntities.size()) inactiveEntities[entityId] = false;
            return true;
        }

        // --- Verwaltung ---
        void clear() {
            // Sparse zurücksetzen (nur bekannte Entities)
            for (Entity e: denseEntities) {
                if (e < sparseIndexByEntity.size()) sparseIndexByEntity[e] = kInvalidEntity;
                if (e < inactiveEntities.size()) inactiveEntities[e] = false;
            }
            denseEntities.clear();
            denseComponents.clear();
        }
        // Prüft ob Entity physisch im SparseSet existiert — unabhängig vom Active-Status.
        bool existsPhysically(Entity entityId) const noexcept {
            if (entityId >= sparseIndexByEntity.size()) return false;
            uint32_t idx = sparseIndexByEntity[entityId];
            if (idx == kInvalidEntity || idx >= denseEntities.size()) return false;
            return denseEntities[idx] == entityId;
        }

        void reserve_sparse(size_t maxEntityIdPlusOne) {
            if (maxEntityIdPlusOne > sparseIndexByEntity.size()) {
                sparseIndexByEntity.resize(maxEntityIdPlusOne, kInvalidEntity);
            }
        }

        void reserve_dense(size_t expectedCount) {
            denseEntities.reserve(expectedCount);
            denseComponents.reserve(expectedCount);
        }

        // Upsert + Referenz zurückgeben
        T &set(Entity entityId, const T &value = T{}) {
            if (existsPhysically(entityId)) {
                setActive(entityId, true);
                denseComponents[sparseIndexByEntity[entityId]] = value;
            } else {
                insert(entityId, value);
            }
            return denseComponents[sparseIndexByEntity[entityId]];
        }

        // Overload für move
        T &set(Entity entityId, T &&value) {
            if (existsPhysically(entityId)) {
                setActive(entityId, true);
                denseComponents[sparseIndexByEntity[entityId]] = std::move(value);
            } else {
                insert(entityId, std::move(value));
            }
            return denseComponents[sparseIndexByEntity[entityId]];
        }


        // --- Iteration (dicht) ---
        const std::vector<Entity> &entities() const noexcept { return denseEntities; }
        std::vector<T> &components() noexcept { return denseComponents; }
        const std::vector<T> &components() const noexcept { return denseComponents; }

        std::vector<Entity> getAllEntitiesEqualTo(const T &needle) const {
            std::vector<Entity> entitiesWithSameComponent;

            const auto &localDenseEntities = denseEntities;
            const auto &localDenseComponents = denseComponents;

            const size_t count = localDenseComponents.size();
            if (count == 0) return entitiesWithSameComponent;

            // Heuristik: wir erwarten nur einen Bruchteil Matches
            entitiesWithSameComponent.reserve(count / 4 + 1);

            for (size_t denseIndex = 0; denseIndex < count; ++denseIndex) {
                const T &componentRef = localDenseComponents[denseIndex];
                if (componentRef == needle) {
                    entitiesWithSameComponent.push_back(localDenseEntities[denseIndex]);
                }
            }
            return entitiesWithSameComponent;
        }

    private:
        bool isInactive(Entity entityId) const noexcept {
            return entityId < inactiveEntities.size() && inactiveEntities[entityId];
        }



        // Liefert dichten Index oder kInvalidEntity – ohne Seiteneffekte
        uint32_t index_for(Entity entityId) const noexcept {
            if (entityId >= sparseIndexByEntity.size()) return kInvalidEntity;
            uint32_t denseIndex = sparseIndexByEntity[entityId];
            if (denseIndex == kInvalidEntity || denseIndex >= denseComponents.size()) return kInvalidEntity;
            return denseIndex;
        }

        void ensure_sparse_capacity(Entity entityId) {
            if (entityId >= sparseIndexByEntity.size()) {
                sparseIndexByEntity.resize(static_cast<size_t>(entityId) + 1u, kInvalidEntity);
            }
        }

        std::vector<uint32_t> sparseIndexByEntity; // Entity -> Index im dichten Array, sonst kInvalidEntity
        std::vector<Entity> denseEntities; // Dichtes Array der Entities (parallel zu Komponenten)
        std::vector<T> denseComponents; // Dichtes Array der Komponenten
        std::vector<bool> inactiveEntities; // Entity -> true wenn deaktiviert (Komponente bleibt erhalten)
    };
} // namespace Ecs
