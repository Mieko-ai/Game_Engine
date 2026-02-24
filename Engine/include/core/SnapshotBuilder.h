#ifndef GAME_ENGINE_SNAPSHOTBUILDER_H
#define GAME_ENGINE_SNAPSHOTBUILDER_H
#include <atomic>
template <typename T>
struct RenderSync {
    T snapshots[3];
    std::atomic<int> currentReadIndex{0};   // welchen der Renderer liest
    std::atomic<int> currentWriteIndex{1};  // in welchen geschrieben wird
};

template <typename T>
class SnapshotBuilder {
public:
    const T& getSnapshot() const {
        int readIndex = sync.currentReadIndex.load(std::memory_order_acquire);
        return sync.snapshots[readIndex];
    }

    void buildSnapshot(const T& newSnapshot) {
        int writeIndex = sync.currentWriteIndex.load(std::memory_order_acquire);

        // Schreibe in den Write-Buffer
        sync.snapshots[writeIndex] = newSnapshot;

        // Finde den nächsten freien Buffer (nicht read, nicht current write)
        int currentRead = sync.currentReadIndex.load(std::memory_order_acquire);
        int nextWrite = -1;
        for (int i = 0; i < 3; ++i) {
            if (i != currentRead && i != writeIndex) {
                nextWrite = i;
                break;
            }
        }

        // Update: der gerade geschriebene Buffer wird der neue Read-Buffer
        sync.currentReadIndex.store(writeIndex, std::memory_order_release);

        // Der gefundene Buffer wird der neue Write-Buffer
        if (nextWrite != -1) {
            sync.currentWriteIndex.store(nextWrite, std::memory_order_release);
        }
        hasWrittenSnapshot.store(true, std::memory_order_release);

    }
    bool hasSnapshot() const {
        return hasWrittenSnapshot.load(std::memory_order_acquire);
    }
private:
    mutable RenderSync<T> sync;
    std::atomic<bool> hasWrittenSnapshot{false};

};

#endif //GAME_ENGINE_SNAPSHOTBUILDER_H