#ifndef GAME_ENGINE_SNAPSHOTBUILDER_H
#define GAME_ENGINE_SNAPSHOTBUILDER_H

#include <atomic>
#include <cstdint>
#include <type_traits>

// SPSC lock-free triple buffer.
//
// Writer-Thread:
//   buildSnapshot(...)
//
// Reader-Thread:
//   getSnapshot()  -> liefert immer den aktuellsten verfügbaren Snapshot
//
// hasSnapshot():
//   true, sobald mindestens einmal ein Snapshot veröffentlicht wurde.
//
// Annahmen:
//   - genau 1 Writer
//   - genau 1 Reader
//   - T ist default-constructible und copy-assignable

template <typename T>
class SnapshotBuilder {
public:
    SnapshotBuilder() = default;
    SnapshotBuilder(const SnapshotBuilder&) = delete;
    SnapshotBuilder& operator=(const SnapshotBuilder&) = delete;
    SnapshotBuilder(SnapshotBuilder&&) = delete;
    SnapshotBuilder& operator=(SnapshotBuilder&&) = delete;

    // ── Writer-Thread ─────────────────────────────────────────────────────────
    void buildSnapshot(const T& newSnapshot) noexcept(noexcept(buffers_[0].value = newSnapshot)) {
        // In den exklusiven Write-Buffer kopieren.
        buffers_[writeIdx_].value = newSnapshot;

        // Den Write-Buffer als "latest" veröffentlichen.
        std::uint8_t expectedState = state_.load(std::memory_order_relaxed);
        const std::uint8_t desiredState = static_cast<std::uint8_t>(writeIdx_ | kDirty);

        while (!state_.compare_exchange_weak(
            expectedState,
            desiredState,
            std::memory_order_release,
            std::memory_order_relaxed))
        {
            // expectedState wird bei Fehlschlag automatisch aktualisiert.
        }

        // Der vorherige latest-Buffer wird zum neuen Write-Buffer.
        writeIdx_ = static_cast<int>(expectedState & kIdxMask);

        hasEverWritten_.store(true, std::memory_order_release);
    }

    // ── Reader-Thread ─────────────────────────────────────────────────────────
    // Die Referenz bleibt stabil bis zum nächsten getSnapshot()-Aufruf.
    [[nodiscard]] const T& getSnapshot() const noexcept {
        std::uint8_t observedState = state_.load(std::memory_order_acquire);

        if ((observedState & kDirty) != 0) {
            // Neuen Snapshot abholen:
            // latestIdx -> readIdx_
            // dirty = 0
            const std::uint8_t desiredState = static_cast<std::uint8_t>(readIdx_);

            while ((observedState & kDirty) != 0 &&
                   !state_.compare_exchange_weak(
                        observedState,
                        desiredState,
                        std::memory_order_acq_rel,
                        std::memory_order_acquire))
            {
                // observedState wird bei Fehlschlag aktualisiert.
            }

            if ((observedState & kDirty) != 0) {
                readIdx_ = static_cast<int>(observedState & kIdxMask);
            }
        }

        return buffers_[readIdx_].value;
    }

    // Wurde mindestens einmal ein Snapshot geschrieben?
    [[nodiscard]] bool hasSnapshot() const noexcept {
        return hasEverWritten_.load(std::memory_order_acquire);
    }

private:
    static constexpr std::uint8_t kDirty       = 0b100;
    static constexpr std::uint8_t kIdxMask     = 0b011;
    static constexpr std::uint8_t kInitialState = 2; // latestIdx=2, dirty=false

    struct alignas(64) BufferSlot {
        T value;
    };

    static_assert(std::is_default_constructible_v<T>,
                  "SnapshotBuilder<T> requires T to be default-constructible.");
    static_assert(std::is_copy_assignable_v<T>,
                  "SnapshotBuilder<T> requires T to be copy-assignable.");

    // Drei getrennte Slots, jeweils auf Cache-Line ausgerichtet.
    alignas(64) BufferSlot buffers_[3]{};

    // Synchronisationszustand: latestIdx (2 Bit) + dirty flag (1 Bit)
    mutable std::atomic<std::uint8_t> state_{kInitialState};
    std::atomic<bool> hasEverWritten_{false};

    // Thread-lokale Indizes: kein Atomic nötig
    alignas(64) int writeIdx_{0};
    mutable int readIdx_{1};
};

#endif // GAME_ENGINE_SNAPSHOTBUILDER_H