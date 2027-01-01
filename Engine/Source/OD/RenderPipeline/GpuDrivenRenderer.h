#pragma once
#include "OD/Defines.h"
#include "OD/Core/Ref.h"
#include <cstdint>
#include <memory>
#include <vector>

namespace OD{

class Scene;
class RenderContext;
struct RenderData;
class Material;
class Framebuffer;
struct Camera;
struct Frustum;
struct CameraRenderPass;

struct OD_API GpuDrivenRendererComponent{
    // Runtime revision for edits to an otherwise static instance.
    uint32_t revision = 0;
    void Invalidate(){ ++revision; }

    template<class Archive>
    void serialize(Archive&){}
};

class OD_API GpuDrivenRenderer{
public:
    GpuDrivenRenderer();
    ~GpuDrivenRenderer();

    void UpdateSources(const RenderContext& context);
    void Prepare(const CameraRenderPass& pass, const std::shared_ptr<Material>& shadowMaterial);
    void PrepareGroups(Scene& scene, const CameraRenderPass& pass, const Ref<Material>& shadowMaterial,
        std::vector<RenderData>& fallback);
    bool OwnsOpaqueDraw(const RenderData& data) const;
    bool OwnsShadowDraw(const RenderData& data) const;
    void DrawShadows(const Frustum& frustum);
    void Draw(bool forwardOnly = false);
    bool HasCameraDraws() const;
    void CullWithHiZ(const Ref<Framebuffer>& depthSource, const Camera& camera);
    void Reset();

private:
    struct State;
    std::unique_ptr<State> state;
};

}
