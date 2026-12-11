#pragma once
#include "OD/Defines.h"
#include "OD/Core/AlignedAllocator.h"
#include "OD/Graphics/Culling.h"
#include "OD/Graphics/Camera.h"
#include "OD/Core/Resource.h"
#include <vector>

namespace OD{

class Mesh;
class UniformBuffer;
class Material;
class InstancingBuffer;

struct RenderDataCullingView{
    Frustum frustum;
    uint32_t visibilityBit = 0;
};

inline uint32_t ComputeRenderDataCullingMask(
    AABB& bounds,
    const std::vector<RenderDataCullingView>& views,
    bool alwaysDraw
){
    uint32_t mask = 0;
    for(const RenderDataCullingView& view : views){
        if(alwaysDraw || bounds.isOnFrustum(view.frustum)){
            mask |= view.visibilityBit;
        }
    }
    return mask;
}

struct OD_API alignas(16) RenderData{
    enum Flag : uint32_t {
        AlwaysDraw        = 1 << 0,
        RenderShadow      = 1 << 1,
        IsDecal           = 1 << 2,
        IsValid           = 1 << 3,

        IsStatic = 1 << 4,
        IsParticle = 1 << 5,
        
        FromModel         = 1 << 6,
        FromMesh          = 1 << 7,
        FromSkinnedModel         = 1 << 8,
        FromSkinnedMesh          = 1 << 9,
        FromCluster          = 1 << 10,
        Occluder             = 1 << 11,
        BoxOccluder          = 1 << 12,
        GpuDrivenCandidate   = 1 << 13,
    };

    AABB aabb;
    Matrix4 targetMatrix = Matrix4(1.0f);

    //Test
    #if 0
    union{
        AlignedVector<Matrix4>* posePalette;
        uint32_t skinnedBuffer;
        uint32_t instancingBuffer;
    };
    #else
    AlignedVector<Matrix4>* posePalette = nullptr;
    uint32_t skinnedBuffer = INVALID_RESOURCE_ID;
    uint32_t instancingBuffer = INVALID_RESOURCE_ID;
    #endif

    uint32_t targetMesh = INVALID_RESOURCE_ID;
    uint32_t targetMaterial = INVALID_RESOURCE_ID;
    uint32_t customShadowPass = INVALID_RESOURCE_ID;
    
    float distance = 0;
    uint32_t entityId = UINT32_MAX;
    int gpuTargetIndex = -1;
    Vector2 lodRange = {-1, 0};
    uint32_t flags = Flag::RenderShadow | Flag::IsValid;//  0;//INFO: This very simple otimization give 2x more performace!!!!!!!!!!!!!!!!!!
    int layer = 0;

    bool MatchesLod(const Camera& camera) const{
        if(lodRange.x < 0) return true;
        const auto viewCenter = camera.view * Vector4(aabb.center, 1.0f);
        const float clipW = camera.projection[2][3] * viewCenter.z + camera.projection[3][3];
        const float halfSize = std::max({aabb.extents.x, aabb.extents.y, aabb.extents.z});
        const float height = halfSize * std::abs(camera.projection[1][1]) / std::max(std::abs(clipW), 0.00001f);
        return height >= lodRange.x && height < lodRange.y;
    }

    inline void SetFlag(RenderData::Flag flag, bool enabled){
        if(enabled){
            flags |= flag;
        } else {
            flags &= ~flag;
        }
    }

    inline bool HasFlag(RenderData::Flag flag) const {
        return (flags & flag) != 0;
    }
};

}
