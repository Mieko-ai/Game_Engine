#pragma once

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstring>
#include <limits>
#include <new>
#include <stdexcept>
#include <type_traits>
#include <utility>

#include "../resources/MeshLibary/MeshLibrary.h"
#include "../resources/ShaderLibary/ShaderLibary.h"
#include "../resources/TexturLibary/TextureManager.h"

struct RenderSnapshot
{
    static_assert(std::is_trivially_copyable_v<ShaderType>);
    static_assert(std::is_trivially_copyable_v<MeshID>);
    static_assert(std::is_trivially_copyable_v<TextureHandle>);
    static_assert(std::is_trivially_copyable_v<Instance3D>);

public:

    RenderSnapshot() = default;

    RenderSnapshot(int maxBatches, int maxInstances)
    {
        reserve(maxBatches, maxInstances);
    }

    ~RenderSnapshot()
    {
        release();
    }

    RenderSnapshot(const RenderSnapshot& other)
    {
        copyFrom(other);
    }

    RenderSnapshot(RenderSnapshot&& other) noexcept
    {
        moveFrom(std::move(other));
    }

    RenderSnapshot& operator=(const RenderSnapshot& other)
    {
        if (this == &other)
            return *this;

        RenderSnapshot tmp(other);
        swap(tmp);

        return *this;
    }

    RenderSnapshot& operator=(RenderSnapshot&& other) noexcept
    {
        if (this == &other)
            return *this;

        release();
        moveFrom(std::move(other));

        return *this;
    }

public:

    void clear() noexcept
    {
        batchCount_    = 0;
        instanceCount_ = 0;
    }

    [[nodiscard]] int batchCount()    const noexcept { return batchCount_;    }
    [[nodiscard]] int instanceCount() const noexcept { return instanceCount_; }
    [[nodiscard]] int maxBatches()    const noexcept { return maxBatches_;    }
    [[nodiscard]] int maxInstances()  const noexcept { return maxInstances_;  }

    [[nodiscard]]
    bool canFitAdditional(
        int additionalBatches,
        int additionalInstances) const noexcept
    {
        return
            batchCount_    + additionalBatches   <= maxBatches_ &&
            instanceCount_ + additionalInstances <= maxInstances_;
    }

    void reserve(int requiredBatches, int requiredInstances)
    {
        if (requiredBatches < 0 || requiredInstances < 0)
            throw std::invalid_argument("negative capacity");

        if (requiredBatches  <= maxBatches_ &&
            requiredInstances <= maxInstances_)
        {
            return;
        }


        const int newMaxBatches =
            maxBatches_ == 0
                ? requiredBatches
                : std::max(requiredBatches, maxBatches_ * 2);

        const int newMaxInstances =
            maxInstances_ == 0
                ? requiredInstances
                : std::max(requiredInstances, maxInstances_ * 2);

        // Compute the full layout once — avoids the duplicate segmentSize
        // calculations that the old allocateBlock / setupPointers pair had.
        Layout newLayout;
        void* newBlock =
            allocateAndLayout(
                newMaxBatches,
                newMaxInstances,
                newLayout);

        if (block_)
        {
            std::memcpy(newLayout.batchShaders,        batchShaders_,        batchCount_    * sizeof(ShaderType));
            std::memcpy(newLayout.batchMeshIDs,         batchMeshIDs_,        batchCount_    * sizeof(MeshID));
            std::memcpy(newLayout.batchTextures,        batchTextures_,       batchCount_    * sizeof(TextureHandle));
            std::memcpy(newLayout.batchOffsets,         batchOffsets_,        batchCount_    * sizeof(int));
            std::memcpy(newLayout.batchCounts,          batchCounts_,         batchCount_    * sizeof(int));
            std::memcpy(newLayout.sortKeys,             sortKeys_,            batchCount_    * sizeof(uint64_t));
            std::memcpy(newLayout.instances,            instances_,           instanceCount_ * sizeof(Instance3D));
            std::memcpy(newLayout.batchLayerMapCounts,  batchLayerMapCounts_, batchCount_    * sizeof(int));
            std::memcpy(newLayout.batchLayerMaps,       batchLayerMaps_,      batchCount_    * 32 * sizeof(int));

            ::operator delete(block_, std::align_val_t{ALIGNMENT});
        }

        applyLayout(newBlock, newLayout, newMaxBatches, newMaxInstances);
    }

    int addBatch(
        ShaderType    shader,
        MeshID        mesh,
        TextureHandle texture,
        uint64_t      sortKey,
        int           offset,
        int           count,
        const int*    layerMap      = nullptr,
        int           layerMapCount = 0)
    {
        if (!canFitAdditional(1, 0))
            reserve(batchCount_ + 1, instanceCount_);

        const int idx = batchCount_++;

        batchShaders_[idx]          = shader;
        batchMeshIDs_[idx]          = mesh;
        batchTextures_[idx]         = texture;
        batchOffsets_[idx]          = offset;
        batchCounts_[idx]           = count;
        sortKeys_[idx]              = sortKey;
        batchLayerMapCounts_[idx]   = layerMapCount;
        if (layerMap && layerMapCount > 0)
            std::memcpy(&batchLayerMaps_[idx * 32], layerMap, layerMapCount * sizeof(int));
        else
            std::memset(&batchLayerMaps_[idx * 32], 0, 32 * sizeof(int));

        return idx;
    }

    Instance3D& addInstance()
    {
        if (!canFitAdditional(0, 1))
            reserve(batchCount_, instanceCount_ + 1);

        return instances_[instanceCount_++];
    }

    [[nodiscard]] const ShaderType*    batchShaders()         const noexcept { return batchShaders_;         }
    [[nodiscard]] const MeshID*        batchMeshIDs()         const noexcept { return batchMeshIDs_;         }
    [[nodiscard]] const TextureHandle* batchTextures()        const noexcept { return batchTextures_;        }
    [[nodiscard]] const uint64_t*      sortKeys()             const noexcept { return sortKeys_;             }
    [[nodiscard]] const int*           batchOffsets()         const noexcept { return batchOffsets_;         }
    [[nodiscard]] const int*           batchCounts()          const noexcept { return batchCounts_;          }
    [[nodiscard]] const Instance3D*    instances()            const noexcept { return instances_;            }
    [[nodiscard]] const int*           batchLayerMapCounts()  const noexcept { return batchLayerMapCounts_;  }
    // stride = 32 ints; batch i → &batchLayerMaps()[i * 32]
    [[nodiscard]] const int*           batchLayerMaps()       const noexcept { return batchLayerMaps_;       }

    void swap(RenderSnapshot& other) noexcept
    {
        using std::swap;

        swap(block_,                other.block_);
        swap(batchShaders_,         other.batchShaders_);
        swap(batchMeshIDs_,         other.batchMeshIDs_);
        swap(batchTextures_,        other.batchTextures_);
        swap(batchOffsets_,         other.batchOffsets_);
        swap(batchCounts_,          other.batchCounts_);
        swap(sortKeys_,             other.sortKeys_);
        swap(instances_,            other.instances_);
        swap(batchLayerMapCounts_,  other.batchLayerMapCounts_);
        swap(batchLayerMaps_,       other.batchLayerMaps_);

        swap(batchCount_,    other.batchCount_);
        swap(instanceCount_, other.instanceCount_);
        swap(maxBatches_,    other.maxBatches_);
        swap(maxInstances_,  other.maxInstances_);
    }

private:

    static constexpr size_t ALIGNMENT = 64;

    struct Layout
    {
        ShaderType*    batchShaders{};
        MeshID*        batchMeshIDs{};
        TextureHandle* batchTextures{};
        int*           batchOffsets{};
        int*           batchCounts{};
        uint64_t*      sortKeys{};
        Instance3D*    instances{};
        int*           batchLayerMapCounts{};
        int*           batchLayerMaps{};
    };

private:

    void*          block_                = nullptr;

    ShaderType*    batchShaders_         = nullptr;
    MeshID*        batchMeshIDs_         = nullptr;
    TextureHandle* batchTextures_        = nullptr;
    int*           batchOffsets_         = nullptr;
    int*           batchCounts_          = nullptr;
    uint64_t*      sortKeys_             = nullptr;
    Instance3D*    instances_            = nullptr;
    int*           batchLayerMapCounts_  = nullptr;
    int*           batchLayerMaps_       = nullptr;

    int batchCount_    = 0;
    int instanceCount_ = 0;
    int maxBatches_    = 0;
    int maxInstances_  = 0;

private:

    static constexpr size_t alignUp(size_t value, size_t alignment)
    {
        return (value + alignment - 1) & ~(alignment - 1);
    }

    static constexpr size_t segmentSize(size_t bytes)
    {
        return alignUp(bytes, ALIGNMENT);
    }

    static size_t checkedMul(size_t a, size_t b)
    {
        if (b != 0 && a > std::numeric_limits<size_t>::max() / b)
            throw std::overflow_error("allocation overflow");

        return a * b;
    }

    // Allocates one contiguous block and fills out every pointer in `layout`.
    // Previously this was split into allocateBlock (computed sizes, allocated)
    // and setupPointers (recomputed the same sizes, set pointers) — each
    // segment size was calculated twice. Now it happens in one pass.
    static void* allocateAndLayout(
        int     maxBatches,
        int     maxInstances,
        Layout& layout)
    {
        const size_t sShaders          = segmentSize(checkedMul(maxBatches,        sizeof(ShaderType)));
        const size_t sMeshes           = segmentSize(checkedMul(maxBatches,        sizeof(MeshID)));
        const size_t sTextures         = segmentSize(checkedMul(maxBatches,        sizeof(TextureHandle)));
        const size_t sOffsets          = segmentSize(checkedMul(maxBatches,        sizeof(int)));
        const size_t sCounts           = segmentSize(checkedMul(maxBatches,        sizeof(int)));
        const size_t sSortKeys         = segmentSize(checkedMul(maxBatches,        sizeof(uint64_t)));
        const size_t sInstances        = segmentSize(checkedMul(maxInstances,      sizeof(Instance3D)));
        const size_t sLayerMapCounts   = segmentSize(checkedMul(maxBatches,        sizeof(int)));
        const size_t sLayerMaps        = segmentSize(checkedMul(maxBatches * 32,   sizeof(int)));

        const size_t total =
            sShaders + sMeshes + sTextures +
            sOffsets + sCounts + sSortKeys +
            sInstances + sLayerMapCounts + sLayerMaps;

        void* block =
            ::operator new(total, std::align_val_t{ALIGNMENT});

        auto* ptr = static_cast<std::byte*>(block);

        layout.batchShaders         = reinterpret_cast<ShaderType*>   (ptr); ptr += sShaders;
        layout.batchMeshIDs         = reinterpret_cast<MeshID*>        (ptr); ptr += sMeshes;
        layout.batchTextures        = reinterpret_cast<TextureHandle*> (ptr); ptr += sTextures;
        layout.batchOffsets         = reinterpret_cast<int*>           (ptr); ptr += sOffsets;
        layout.batchCounts          = reinterpret_cast<int*>           (ptr); ptr += sCounts;
        layout.sortKeys             = reinterpret_cast<uint64_t*>      (ptr); ptr += sSortKeys;
        layout.instances            = reinterpret_cast<Instance3D*>    (ptr); ptr += sInstances;
        layout.batchLayerMapCounts  = reinterpret_cast<int*>           (ptr); ptr += sLayerMapCounts;
        layout.batchLayerMaps       = reinterpret_cast<int*>           (ptr);

        return block;
    }

    void applyLayout(
        void*         block,
        const Layout& layout,
        int           maxBatches,
        int           maxInstances)
    {
        block_                = block;
        batchShaders_         = layout.batchShaders;
        batchMeshIDs_         = layout.batchMeshIDs;
        batchTextures_        = layout.batchTextures;
        batchOffsets_         = layout.batchOffsets;
        batchCounts_          = layout.batchCounts;
        sortKeys_             = layout.sortKeys;
        instances_            = layout.instances;
        batchLayerMapCounts_  = layout.batchLayerMapCounts;
        batchLayerMaps_       = layout.batchLayerMaps;
        maxBatches_           = maxBatches;
        maxInstances_         = maxInstances;
    }

    void release() noexcept
    {
        if (block_)
            ::operator delete(block_, std::align_val_t{ALIGNMENT});

        block_                = nullptr;
        batchShaders_         = nullptr;
        batchMeshIDs_         = nullptr;
        batchTextures_        = nullptr;
        batchOffsets_         = nullptr;
        batchCounts_          = nullptr;
        sortKeys_             = nullptr;
        instances_            = nullptr;
        batchLayerMapCounts_  = nullptr;
        batchLayerMaps_       = nullptr;

        batchCount_    = 0;
        instanceCount_ = 0;
        maxBatches_    = 0;
        maxInstances_  = 0;
    }

    void moveFrom(RenderSnapshot&& other) noexcept
    {
        swap(other);
    }

    void copyFrom(const RenderSnapshot& other)
    {
        reserve(other.maxBatches_, other.maxInstances_);

        batchCount_    = other.batchCount_;
        instanceCount_ = other.instanceCount_;

        std::memcpy(batchShaders_,        other.batchShaders_,        batchCount_    * sizeof(ShaderType));
        std::memcpy(batchMeshIDs_,        other.batchMeshIDs_,        batchCount_    * sizeof(MeshID));
        std::memcpy(batchTextures_,       other.batchTextures_,       batchCount_    * sizeof(TextureHandle));
        std::memcpy(batchOffsets_,        other.batchOffsets_,        batchCount_    * sizeof(int));
        std::memcpy(batchCounts_,         other.batchCounts_,         batchCount_    * sizeof(int));
        std::memcpy(sortKeys_,            other.sortKeys_,            batchCount_    * sizeof(uint64_t));
        std::memcpy(instances_,           other.instances_,           instanceCount_ * sizeof(Instance3D));
        std::memcpy(batchLayerMapCounts_, other.batchLayerMapCounts_, batchCount_    * sizeof(int));
        std::memcpy(batchLayerMaps_,      other.batchLayerMaps_,      batchCount_    * 32 * sizeof(int));
    }
};
