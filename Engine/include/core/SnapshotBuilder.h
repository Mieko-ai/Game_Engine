#ifndef GAME_ENGINE_SNAPSHOTBUILDER_H
#define GAME_ENGINE_SNAPSHOTBUILDER_H

#include <atomic>
#include <cstdint>
#include <type_traits>

// SPSC lock-free triple buffer.
//
// Writer-Thread:
//   Variante A (zero-copy):
//     T& w = builder.getWriteBuffer();
//     w.clear(); w.addBatch(...); ...
//     builder.publish();
//
//   Variante B (mit bestehendem Objekt):
//     builder.buildSnapshot(mySnapshot);  // macht intern eine Kopie
//
// Reader-Thread:
//   const T& snap = builder.getSnapshot();
//   // Referenz bleibt stabil bis zum naechsten getSnapshot()-Aufruf.
//
// hasSnapshot():
//   true, sobald mindestens einmal publish() / buildSnapshot() aufgerufen wurde.
//
// Annahmen:
//   - genau 1 Writer
//   - genau 1 Reader
//   - T ist default-constructible und copy-assignable

template <typename T>
class SnapshotBuilder
{
public:
    SnapshotBuilder() = default;
    SnapshotBuilder(const SnapshotBuilder&)            = delete;
    SnapshotBuilder& operator=(const SnapshotBuilder&) = delete;
    SnapshotBuilder(SnapshotBuilder&&)                 = delete;
    SnapshotBuilder& operator=(SnapshotBuilder&&)      = delete;

    // ── Writer-Thread: zero-copy ──────────────────────────────────────────────
    // Direkter Zugriff auf den exklusiven Write-Slot.
    // Nach dem Befuellen publish() aufrufen.
    // Darf NUR vom Writer-Thread aufgerufen werden.
    [[nodiscard]]
    T& getWriteBuffer() noexcept
    {
        return buffers_[writeIdx_].value;
    }

    // Veroeffentlicht den zuletzt via getWriteBuffer() befuellten Slot.
    // Darf NUR vom Writer-Thread aufgerufen werden.
    void publish() noexcept
    {
        // Aktuellen writeIdx_ als neuen "latest" setzen (dirty=1).
        std::uint8_t expected =
            state_.load(std::memory_order_relaxed);

        const std::uint8_t desired =
            static_cast<std::uint8_t>(writeIdx_ | kDirty);

        while (!state_.compare_exchange_weak(
            expected,
            desired,
            std::memory_order_release,
            std::memory_order_relaxed))
        {
            // expected wird bei Fehlschlag automatisch aktualisiert.
        }

        // Der vorherige latest-Slot wird zum neuen Write-Slot.
        writeIdx_ = static_cast<int>(expected & kIdxMask);

        hasEverWritten_.store(true, std::memory_order_release);
    }

    // ── Writer-Thread: mit Kopie (Variante B) ────────────────────────────────
    // Kopiert newSnapshot in den Write-Slot und ruft dann publish() auf.
    // Nuetzlich, wenn das Snapshot-Objekt extern aufgebaut wird.
    void buildSnapshot(const T& newSnapshot)
        noexcept(noexcept(buffers_[0].value = newSnapshot))
    {
        buffers_[writeIdx_].value = newSnapshot;
        publish();
    }

    // ── Reader-Thread ─────────────────────────────────────────────────────────
    // Gibt eine Referenz auf den aktuellsten Snapshot zurueck.
    // Die Referenz bleibt stabil bis zum naechsten getSnapshot()-Aufruf.
    [[nodiscard]]
    const T& getSnapshot() const noexcept
    {
        std::uint8_t observed =
            state_.load(std::memory_order_acquire);

        if ((observed & kDirty) == 0)
        {
            // Kein neuer Snapshot verfuegbar.
            return buffers_[readIdx_].value;
        }

        // Neuen latest-Index lesen, bevor wir den CAS durchfuehren.
        const int newLatestIdx =
            static_cast<int>(observed & kIdxMask);

        // State auf (readIdx_ | dirty=0) setzen:
        // Wir tauschen unseren aktuellen readIdx_ als neuen "latest" ein.
        // Der Writer bekommt dadurch unseren alten Read-Slot als naechsten
        // Write-Slot, sobald er selbst wieder published.
        std::uint8_t desired =
            static_cast<std::uint8_t>(readIdx_); // dirty=0

        while ((observed & kDirty) != 0 &&
               !state_.compare_exchange_weak(
                   observed,
                   desired,
                   std::memory_order_acq_rel,
                   std::memory_order_acquire))
        {
            // observed aktualisiert: neuen latest-Index merken falls er
            // sich zwischen zwei Iterationen geaendert hat.
            desired = static_cast<std::uint8_t>(readIdx_); // dirty=0, unveraendert
        }

        // CAS erfolgreich: observed enthaelt den Zustand VOR unserem Tausch,
        // also den tatsaechlichen latest-Index den wir jetzt lesen sollen.
        if ((observed & kDirty) != 0)
        {
            readIdx_ = static_cast<int>(observed & kIdxMask);
        }

        return buffers_[readIdx_].value;
    }

    // Wurde mindestens einmal ein Snapshot veroeffentlicht?
    [[nodiscard]]
    bool hasSnapshot() const noexcept
    {
        return hasEverWritten_.load(std::memory_order_acquire);
    }

private:
    static constexpr std::uint8_t kDirty        = 0b100;
    static constexpr std::uint8_t kIdxMask      = 0b011;
    static constexpr std::uint8_t kInitialState = 2; // latestIdx=2, dirty=false

    struct alignas(64) BufferSlot
    {
        T value;
    };

    static_assert(std::is_default_constructible_v<T>,
        "SnapshotBuilder<T> requires T to be default-constructible.");
    static_assert(std::is_copy_assignable_v<T>,
        "SnapshotBuilder<T> requires T to be copy-assignable.");

    // Drei Cache-Line-ausgerichtete Slots.
    alignas(64) BufferSlot buffers_[3]{};

    // Synchronisationszustand: latestIdx (2 Bit) | dirty (1 Bit)
    mutable std::atomic<std::uint8_t> state_{kInitialState};
    std::atomic<bool> hasEverWritten_{false};

    // Thread-lokale Indizes: kein Atomic noetig.
    alignas(64) int writeIdx_{0};
    mutable int     readIdx_{1};
};

#endif // GAME_ENGINE_SNAPSHOTBUILDER_H