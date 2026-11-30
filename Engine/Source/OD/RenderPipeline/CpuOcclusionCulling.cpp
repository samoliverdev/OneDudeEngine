#include "OD/pch.h"
#include "CpuOcclusionCulling.h"

//#define OD_HAS_MOC
#undef OD_HAS_MOC

#if OD_HAS_MOC
#include "RenderData.h"
#include "OD/Core/ResourceManager.h"
#include "OD/Graphics/Camera.h"
#include "OD/Graphics/Material.h"
#include "OD/Graphics/Mesh.h"
#include <MaskedOcclusionCulling/MaskedOcclusionCulling.h>
#include <algorithm>
#include <cmath>
#include <limits>
#endif

namespace OD{

#if OD_HAS_MOC
namespace {

class MaskedCpuOcclusionCulling final : public CpuOcclusionCulling{
public:
    bool Begin(const Camera& camera) override{
        // MOC uses 1/w as depth and requires a standard perspective projection.
        const auto& p = camera.projection;
        if(!buffer || camera.width <= 0 || camera.height <= 0 ||
           !(camera.nearClip > 0 && camera.farClip > camera.nearClip) ||
           p[0][3] != 0 || p[1][3] != 0 || p[2][3] != -1 || p[3][3] != 0 ||
           p[0][2] != 0 || p[1][2] != 0) return false;

        viewProjection = p * camera.view;
        nearClip = camera.nearClip;
        const int newHeight = (static_cast<int>(std::clamp(512.0f * camera.height / camera.width, 4.0f, 1024.0f)) + 3) & ~3;
        if(height != newHeight){
            height = newHeight;
            buffer->SetResolution(width, height);
        }
        buffer->SetNearClipPlane(nearClip);
        buffer->ClearBuffer();
        hasOccluders = false;
        return true;
    }

    void Rasterize(const RenderData& data) override{
        auto& resources = ResourceManager::Get();
        auto* mesh = resources.GetAllocatorView<Mesh>()->Get(data.targetMesh);
        auto* material = resources.GetAllocatorView<Material>()->Get(data.targetMaterial);
        if(!mesh || !material || mesh->drawMode != MeshDrawMode::TRIANGLES ||
           mesh->vertices.empty() || mesh->indices.empty() || material->MainPass() < 0 ||
           material->IsBlend()) return;

        const auto& shaders = material->CurrentShader(material->MainPass()).drawTypes;
        const auto& shader = material->EnableInstancingValid() && shaders[2] ? shaders[2] : shaders[0];
        if(!shader || shader->IsBlend() || !shader->IsDepthMask() ||
           shader->GetCullFace() == CullFace::FRONT_AND_BACK) return;
        const auto depthTest = shader->GetDepthTest();
        if(depthTest != DepthTest::LESS && depthTest != DepthTest::LESS_EQUAL) return;

        Matrix4 model = data.targetMatrix;
        // RenderData packs instance metadata into the bottom row of the affine transform.
        model[0][3] = model[1][3] = model[2][3] = 0;
        model[3][3] = 1;
        auto winding = MaskedOcclusionCulling::BACKFACE_NONE;
        if(shader->GetCullFace() == CullFace::BACK) winding = MaskedOcclusionCulling::BACKFACE_CW;
        if(shader->GetCullFace() == CullFace::FRONT) winding = MaskedOcclusionCulling::BACKFACE_CCW;
        RasterizeGeometry(viewProjection * model, mesh->vertices.data(), mesh->vertices.size(),
            mesh->indices.data(), mesh->indices.size(), winding);
    }

    void RasterizeBox(const Matrix4& model, const Vector3& center, const Vector3& size) override{
        const Vector3 half = size * 0.5f;
        const Vector3 min = center - half;
        const Vector3 max = center + half;
        const Vector3 corners[] = {
            {min.x, min.y, min.z}, {max.x, min.y, min.z}, {max.x, max.y, min.z}, {min.x, max.y, min.z},
            {min.x, min.y, max.z}, {max.x, min.y, max.z}, {max.x, max.y, max.z}, {min.x, max.y, max.z}
        };
        static constexpr unsigned int indices[] = {
            0, 2, 1, 0, 3, 2, // -Z
            4, 5, 6, 4, 6, 7, // +Z
            0, 4, 7, 0, 7, 3, // -X
            1, 2, 6, 1, 6, 5, // +X
            0, 1, 5, 0, 5, 4, // -Y
            3, 7, 6, 3, 6, 2  // +Y
        };
        const auto winding = math::determinant(model) < 0 ? MaskedOcclusionCulling::BACKFACE_CCW
                                                         : MaskedOcclusionCulling::BACKFACE_CW;
        RasterizeGeometry(viewProjection * model, corners, std::size(corners), indices, std::size(indices), winding);
    }

    bool IsOccluded(const AABB& bounds) const override{
        if(!hasOccluders || bounds.extents == Vector3(0)) return false;

        const float infinity = std::numeric_limits<float>::infinity();
        Vector2 minXY(infinity);
        Vector2 maxXY(-infinity);
        float minW = infinity;
        for(int i = 0; i < 8; ++i){
            const Vector3 corner = bounds.center + bounds.extents * Vector3(
                i & 1 ? 1 : -1, i & 2 ? 1 : -1, i & 4 ? 1 : -1
            );
            const Vector4 clip = viewProjection * Vector4(corner, 1);
            if(!std::isfinite(clip.w) || clip.w <= nearClip ||
               !std::isfinite(clip.x) || !std::isfinite(clip.y)) return false;

            const Vector2 ndc = Vector2(clip) / clip.w;
            minXY = math::min(minXY, ndc);
            maxXY = math::max(maxXY, ndc);
            minW = std::min(minW, clip.w);
        }

        // Expand the query by one buffer pixel and bias its depth toward the camera.
        const Vector2 padding(2.0f / width, 2.0f / height);
        minXY -= padding;
        maxXY += padding;
        return buffer->TestRect(minXY.x, minXY.y, maxXY.x, maxXY.y, minW * 0.999f) ==
            MaskedOcclusionCulling::OCCLUDED;
    }

private:
    void RasterizeGeometry(const Matrix4& toClip, const Vector3* vertices, size_t vertexCount,
        const unsigned int* indices, size_t indexCount, MaskedOcclusionCulling::BackfaceWinding winding){
        clipVertices.clear();
        clipVertices.reserve(vertexCount * 4);
        for(size_t i = 0; i < vertexCount; ++i){
            const Vector4 clip = toClip * Vector4(vertices[i], 1);
            clipVertices.push_back(clip.x);
            clipVertices.push_back(clip.y);
            clipVertices.push_back(clip.z);
            clipVertices.push_back(clip.w);
        }

        // MOC handles the near and side planes. Omit triangles that cross the GPU far plane.
        clipIndices.clear();
        clipIndices.reserve(indexCount);
        for(size_t i = 0; i + 2 < indexCount; i += 3){
            if(FitsFarPlane(indices[i]) && FitsFarPlane(indices[i + 1]) && FitsFarPlane(indices[i + 2])){
                clipIndices.insert(clipIndices.end(), indices + i, indices + i + 3);
            }
        }
        if(clipIndices.empty()) return;

        const auto result = buffer->RenderTriangles(
            clipVertices.data(), clipIndices.data(), static_cast<int>(clipIndices.size() / 3), nullptr, winding
        );
        hasOccluders |= result == MaskedOcclusionCulling::VISIBLE;
    }

    bool FitsFarPlane(unsigned int index) const{
        const size_t offset = static_cast<size_t>(index) * 4;
        if(offset >= clipVertices.size()) return false;
        return std::isfinite(clipVertices[offset]) && std::isfinite(clipVertices[offset + 1]) &&
               std::isfinite(clipVertices[offset + 2]) && std::isfinite(clipVertices[offset + 3]) &&
               clipVertices[offset + 2] <= clipVertices[offset + 3];
    }

    std::unique_ptr<MaskedOcclusionCulling, decltype(&MaskedOcclusionCulling::Destroy)> buffer{
        MaskedOcclusionCulling::Create(), &MaskedOcclusionCulling::Destroy
    };
    static constexpr int width = 512;
    int height = 0;
    float nearClip = 0;
    bool hasOccluders = false;
    Matrix4 viewProjection;
    std::vector<float> clipVertices;
    std::vector<unsigned int> clipIndices;
};

}
#endif

std::unique_ptr<CpuOcclusionCulling> CpuOcclusionCulling::Create(){
#if OD_HAS_MOC
    return std::make_unique<MaskedCpuOcclusionCulling>();
#else
    return nullptr;
#endif
}

}
