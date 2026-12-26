#pragma once
#include "OD/Core/MathFwd.h"
#include <memory>

namespace OD{

struct AABB;
struct Camera;
struct RenderData;

class CpuOcclusionCulling{
public:
    virtual ~CpuOcclusionCulling() = default;
    virtual bool Begin(const Camera& camera) = 0;
    virtual void Rasterize(const RenderData& data) = 0;
    virtual void RasterizeBox(const Matrix4& model, const Vector3& center, const Vector3& size) = 0;
    virtual bool IsOccluded(const AABB& bounds) const = 0;

    static std::unique_ptr<CpuOcclusionCulling> Create();
};

}
