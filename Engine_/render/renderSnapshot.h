#pragma once

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <new>
#include <stdexcept>
#include <type_traits>
#include <utility>

#include "../resources/MeshLibary/MeshLibrary.h"
#include "../resources/ShaderLibary/ShaderLibary.h"
#include "../resources/TexturLibary/TextureManager.h"

enum class RenderAlphaMode : uint8_t { Legacy, Opaque, Mask, Blend };

struct RenderBatchState {
    RenderAlphaMode alphaMode = RenderAlphaMode::Legacy;
    float alphaCutoff = 0.5f;
    bool doubleSided = true;
    bool outline = false;
};

struct RenderSnapshot
{
    struct BoneMatrix
    {
        float values[16]{}; // column-major, wie glm::mat4 / GLSL mat4
    };

    static_assert(std::is_trivially_copyable_v<ShaderType>);
    static_assert(std::is_trivially_copyable_v<MeshID>);
    static_assert(std::is_trivially_copyable_v<TextureHandle>);
    static_assert(std::is_trivially_copyable_v<Instance3D>);
    static_assert(std::is_trivially_copyable_v<BoneMatrix>);
    static_assert(std::is_trivially_copyable_v<RenderBatchState>);

public:

    RenderSnapshot() = default;

    RenderSnapshot(int maxBatches, int maxInstances, int maxBoneMatrices = 0)
    {
        reserve(maxBatches, maxInstances, maxBoneMatrices);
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
        boneMatrixCount_ = 0;
    }

    [[nodiscard]] int batchCount()    const noexcept { return batchCount_;    }
    [[nodiscard]] int instanceCount() const noexcept { return instanceCount_; }
    [[nodiscard]] int maxBatches()    const noexcept { return maxBatches_;    }
    [[nodiscard]] int maxInstances()  const noexcept { return maxInstances_;  }
    [[nodiscard]] int boneMatrixCount() const noexcept { return boneMatrixCount_; }
    [[nodiscard]] int maxBoneMatrices() const noexcept { return maxBoneMatrices_; }

    // Wann dieser Snapshot entstand und welchen Zeitschritt er abdeckt. Der
    // Render-Thread leitet daraus sein Interpolationsgewicht ab (s. Instance3D):
    // er blendet vom vorigen zum aktuellen Tick, waehrend der naechste entsteht.
    void setPublishTiming(double time, float dt) noexcept
    {
        publishTime_ = time;
        publishDt_   = dt;
    }
    [[nodiscard]] double publishTime() const noexcept { return publishTime_; }
    [[nodiscard]] float  publishDt()   const noexcept { return publishDt_;   }

    [[nodiscard]]
    bool canFitAdditional(
        int additionalBatches,
        int additionalInstances,
        int additionalBoneMatrices = 0) const noexcept
    {
        return
            batchCount_    + additionalBatches   <= maxBatches_ &&
            instanceCount_ + additionalInstances <= maxInstances_ &&
            boneMatrixCount_ + additionalBoneMatrices <= maxBoneMatrices_;
    }

    void reserve(int requiredBatches, int requiredInstances, int requiredBoneMatrices = 0)
    {
        if (requiredBatches < 0 || requiredInstances < 0 || requiredBoneMatrices < 0)
            throw std::invalid_argument("negative capacity");

        if (requiredBatches  <= maxBatches_ &&
            requiredInstances <= maxInstances_ &&
            requiredBoneMatrices <= maxBoneMatrices_)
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

        const int newMaxBoneMatrices =
            maxBoneMatrices_ == 0
                ? requiredBoneMatrices
                : std::max(requiredBoneMatrices, maxBoneMatrices_ * 2);

        // Compute the full layout once — avoids the duplicate segmentSize
        // calculations that the old allocateBlock / setupPointers pair had.
        Layout newLayout;
        void* newBlock =
            allocateAndLayout(
                newMaxBatches,
                newMaxInstances,
                newMaxBoneMatrices,
                newLayout);

        if (block_)
        {
            std::memcpy(newLayout.batchShaders,        batchShaders_,        batchCount_    * sizeof(ShaderType));
            std::memcpy(newLayout.batchMeshIDs,         batchMeshIDs_,        batchCount_    * sizeof(MeshID));
            std::memcpy(newLayout.batchTextures,        batchTextures_,       batchCount_    * sizeof(TextureHandle));
            std::memcpy(newLayout.batchOffsets,         batchOffsets_,        batchCount_    * sizeof(int));
            std::memcpy(newLayout.batchCounts,          batchCounts_,         batchCount_    * sizeof(int));
            std::memcpy(newLayout.instances,            instances_,           instanceCount_ * sizeof(Instance3D));
            std::memcpy(newLayout.batchLayerMapCounts,  batchLayerMapCounts_, batchCount_    * sizeof(int));
            std::memcpy(newLayout.batchLayerMaps,       batchLayerMaps_,      batchCount_    * 32 * sizeof(int));
            std::memcpy(newLayout.batchStates,          batchStates_,         batchCount_    * sizeof(RenderBatchState));
            std::memcpy(newLayout.boneMatrices,         boneMatrices_,        boneMatrixCount_ * sizeof(BoneMatrix));

            ::operator delete(block_, std::align_val_t{ALIGNMENT});
        }

        applyLayout(newBlock, newLayout, newMaxBatches, newMaxInstances, newMaxBoneMatrices);
    }

    int addBatch(
        ShaderType    shader,
        MeshID        mesh,
        TextureHandle texture,
        int           offset,
        int           count,
        const int*    layerMap      = nullptr,
        int           layerMapCount = 0,
        RenderBatchState state = {})
    {
        if (!canFitAdditional(1, 0))
            reserve(batchCount_ + 1, instanceCount_);

        const int idx = batchCount_++;

        batchShaders_[idx]          = shader;
        batchMeshIDs_[idx]          = mesh;
        batchTextures_[idx]         = texture;
        batchOffsets_[idx]          = offset;
        batchCounts_[idx]           = count;
        batchLayerMapCounts_[idx]   = layerMapCount;
        batchStates_[idx]           = state;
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

    int addBoneMatrix(const glm::mat4& matrix)
    {
        if (!canFitAdditional(0, 0, 1))
            reserve(batchCount_, instanceCount_, boneMatrixCount_ + 1);

        BoneMatrix& dst = boneMatrices_[boneMatrixCount_];
        for (int column = 0; column < 4; ++column)
            for (int row = 0; row < 4; ++row)
                dst.values[column * 4 + row] = matrix[column][row];
        return boneMatrixCount_++;
    }

    [[nodiscard]] const ShaderType*    batchShaders()         const noexcept { return batchShaders_;         }
    [[nodiscard]] const MeshID*        batchMeshIDs()         const noexcept { return batchMeshIDs_;         }
    [[nodiscard]] const TextureHandle* batchTextures()        const noexcept { return batchTextures_;        }
    [[nodiscard]] const int*           batchOffsets()         const noexcept { return batchOffsets_;         }
    [[nodiscard]] const int*           batchCounts()          const noexcept { return batchCounts_;          }
    [[nodiscard]] const Instance3D*    instances()            const noexcept { return instances_;            }
    [[nodiscard]] const int*           batchLayerMapCounts()  const noexcept { return batchLayerMapCounts_;  }
    // stride = 32 ints; batch i → &batchLayerMaps()[i * 32]
    [[nodiscard]] const int*           batchLayerMaps()       const noexcept { return batchLayerMaps_;       }
    [[nodiscard]] const RenderBatchState* batchStates()       const noexcept { return batchStates_;          }
    [[nodiscard]] const BoneMatrix*    boneMatrices()         const noexcept { return boneMatrices_;         }

    void swap(RenderSnapshot& other) noexcept
    {
        using std::swap;

        swap(block_,                other.block_);
        swap(batchShaders_,         other.batchShaders_);
        swap(batchMeshIDs_,         other.batchMeshIDs_);
        swap(batchTextures_,        other.batchTextures_);
        swap(batchOffsets_,         other.batchOffsets_);
        swap(batchCounts_,          other.batchCounts_);
        swap(instances_,            other.instances_);
        swap(batchLayerMapCounts_,  other.batchLayerMapCounts_);
        swap(batchLayerMaps_,       other.batchLayerMaps_);
        swap(batchStates_,          other.batchStates_);
        swap(boneMatrices_,         other.boneMatrices_);

        swap(publishTime_,   other.publishTime_);
        swap(publishDt_,     other.publishDt_);

        swap(batchCount_,    other.batchCount_);
        swap(instanceCount_, other.instanceCount_);
        swap(boneMatrixCount_, other.boneMatrixCount_);
        swap(maxBatches_,    other.maxBatches_);
        swap(maxInstances_,  other.maxInstances_);
        swap(maxBoneMatrices_, other.maxBoneMatrices_);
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
        Instance3D*    instances{};
        int*           batchLayerMapCounts{};
        int*           batchLayerMaps{};
        RenderBatchState* batchStates{};
        BoneMatrix*    boneMatrices{};
    };

private:

    void*          block_                = nullptr;

    ShaderType*    batchShaders_         = nullptr;
    MeshID*        batchMeshIDs_         = nullptr;
    TextureHandle* batchTextures_        = nullptr;
    int*           batchOffsets_         = nullptr;
    int*           batchCounts_          = nullptr;
    Instance3D*    instances_            = nullptr;
    int*           batchLayerMapCounts_  = nullptr;
    int*           batchLayerMaps_       = nullptr;
    RenderBatchState* batchStates_       = nullptr;
    BoneMatrix*    boneMatrices_         = nullptr;

    double publishTime_ = 0.0;
    float  publishDt_   = 0.0f;

    int batchCount_    = 0;
    int instanceCount_ = 0;
    int boneMatrixCount_ = 0;
    int maxBatches_    = 0;
    int maxInstances_  = 0;
    int maxBoneMatrices_ = 0;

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
        int     maxBoneMatrices,
        Layout& layout)
    {
        const size_t sShaders          = segmentSize(checkedMul(maxBatches,        sizeof(ShaderType)));
        const size_t sMeshes           = segmentSize(checkedMul(maxBatches,        sizeof(MeshID)));
        const size_t sTextures         = segmentSize(checkedMul(maxBatches,        sizeof(TextureHandle)));
        const size_t sOffsets          = segmentSize(checkedMul(maxBatches,        sizeof(int)));
        const size_t sCounts           = segmentSize(checkedMul(maxBatches,        sizeof(int)));
        const size_t sInstances        = segmentSize(checkedMul(maxInstances,      sizeof(Instance3D)));
        const size_t sLayerMapCounts   = segmentSize(checkedMul(maxBatches,        sizeof(int)));
        const size_t sLayerMaps        = segmentSize(checkedMul(maxBatches * 32,   sizeof(int)));
        const size_t sBatchStates      = segmentSize(checkedMul(maxBatches,        sizeof(RenderBatchState)));
        const size_t sBoneMatrices     = segmentSize(checkedMul(maxBoneMatrices,   sizeof(BoneMatrix)));

        const size_t total =
            sShaders + sMeshes + sTextures +
            sOffsets + sCounts +
            sInstances + sLayerMapCounts + sLayerMaps + sBatchStates + sBoneMatrices;

        void* block =
            ::operator new(total, std::align_val_t{ALIGNMENT});

        auto* ptr = static_cast<std::byte*>(block);

        layout.batchShaders         = reinterpret_cast<ShaderType*>   (ptr); ptr += sShaders;
        layout.batchMeshIDs         = reinterpret_cast<MeshID*>        (ptr); ptr += sMeshes;
        layout.batchTextures        = reinterpret_cast<TextureHandle*> (ptr); ptr += sTextures;
        layout.batchOffsets         = reinterpret_cast<int*>           (ptr); ptr += sOffsets;
        layout.batchCounts          = reinterpret_cast<int*>           (ptr); ptr += sCounts;
        layout.instances            = reinterpret_cast<Instance3D*>    (ptr); ptr += sInstances;
        layout.batchLayerMapCounts  = reinterpret_cast<int*>           (ptr); ptr += sLayerMapCounts;
        layout.batchLayerMaps       = reinterpret_cast<int*>           (ptr); ptr += sLayerMaps;
        layout.batchStates          = reinterpret_cast<RenderBatchState*>(ptr); ptr += sBatchStates;
        layout.boneMatrices         = reinterpret_cast<BoneMatrix*>    (ptr);

        return block;
    }

    void applyLayout(
        void*         block,
        const Layout& layout,
        int           maxBatches,
        int           maxInstances,
        int           maxBoneMatrices)
    {
        block_                = block;
        batchShaders_         = layout.batchShaders;
        batchMeshIDs_         = layout.batchMeshIDs;
        batchTextures_        = layout.batchTextures;
        batchOffsets_         = layout.batchOffsets;
        batchCounts_          = layout.batchCounts;
        instances_            = layout.instances;
        batchLayerMapCounts_  = layout.batchLayerMapCounts;
        batchLayerMaps_       = layout.batchLayerMaps;
        batchStates_          = layout.batchStates;
        boneMatrices_         = layout.boneMatrices;
        maxBatches_           = maxBatches;
        maxInstances_         = maxInstances;
        maxBoneMatrices_      = maxBoneMatrices;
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
        instances_            = nullptr;
        batchLayerMapCounts_  = nullptr;
        batchLayerMaps_       = nullptr;
        batchStates_          = nullptr;
        boneMatrices_         = nullptr;

        batchCount_    = 0;
        instanceCount_ = 0;
        boneMatrixCount_ = 0;
        maxBatches_    = 0;
        maxInstances_  = 0;
        maxBoneMatrices_ = 0;
    }

    void moveFrom(RenderSnapshot&& other) noexcept
    {
        swap(other);
    }

    void copyFrom(const RenderSnapshot& other)
    {
        reserve(other.maxBatches_, other.maxInstances_, other.maxBoneMatrices_);

        publishTime_   = other.publishTime_;
        publishDt_     = other.publishDt_;
        batchCount_    = other.batchCount_;
        instanceCount_ = other.instanceCount_;
        boneMatrixCount_ = other.boneMatrixCount_;

        std::memcpy(batchShaders_,        other.batchShaders_,        batchCount_    * sizeof(ShaderType));
        std::memcpy(batchMeshIDs_,        other.batchMeshIDs_,        batchCount_    * sizeof(MeshID));
        std::memcpy(batchTextures_,       other.batchTextures_,       batchCount_    * sizeof(TextureHandle));
        std::memcpy(batchOffsets_,        other.batchOffsets_,        batchCount_    * sizeof(int));
        std::memcpy(batchCounts_,         other.batchCounts_,         batchCount_    * sizeof(int));
        std::memcpy(instances_,           other.instances_,           instanceCount_ * sizeof(Instance3D));
        std::memcpy(batchLayerMapCounts_, other.batchLayerMapCounts_, batchCount_    * sizeof(int));
        std::memcpy(batchLayerMaps_,      other.batchLayerMaps_,      batchCount_    * 32 * sizeof(int));
        std::memcpy(batchStates_,         other.batchStates_,         batchCount_    * sizeof(RenderBatchState));
        std::memcpy(boneMatrices_,        other.boneMatrices_,        boneMatrixCount_ * sizeof(BoneMatrix));
    }
};
