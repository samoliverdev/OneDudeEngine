#pragma once
#include "OD/Core/AlignedAllocator.h"
#include "OD/Core/Math.h"
#include "OD/Graphics/UniformBuffer.h"

namespace OD{

struct SkinnedPalette {
    bool useSkinnedData = false;
    bool skipSkinnedDataUpdate = false;
    Ref<UniformBuffer> skinnedData;
    uint64_t uploadFrame = UINT64_MAX;

    SkinnedPalette() = default;
    // Duplicated entities may animate independently.
    SkinnedPalette(const SkinnedPalette& src): useSkinnedData(src.useSkinnedData) {}
    SkinnedPalette& operator=(const SkinnedPalette& src){
        if(this != &src) *this = SkinnedPalette(src);
        return *this;
    }
    SkinnedPalette(SkinnedPalette&&) noexcept = default;
    SkinnedPalette& operator=(SkinnedPalette&&) noexcept = default;
};

}
