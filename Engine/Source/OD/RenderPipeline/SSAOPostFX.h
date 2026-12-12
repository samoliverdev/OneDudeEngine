#pragma once
#include "RendererFeature.h"
#include "OD/Serialization/SerializationBase.h"

namespace OD{

class Framebuffer;
class Material;
class Texture2D;

class OD_API SSAOFeature: public RendererFeatureBase<SSAOFeature>, RenderPass{
public:
    float intensity = 0.5f;
    float radius = 0.5f;
    float bias = 0.025f;
    bool publishGlobalAO = false;
    bool compose = true;
    bool useBentNormals = false;

    enum class ResolutionMode{Full, Half, Quarter};
    ResolutionMode resolutionMode = ResolutionMode::Full;

    enum class UpsampleMode{Bilateral, Guided, SurfacePlane};
    UpsampleMode upsampleMode = UpsampleMode::Bilateral;

    enum class DebugView { Off, AmbientOcclusion, BentNormals };
    DebugView debugView = DebugView::Off;

    SSAOFeature();
    void AddRenderPasses(IRenderer& renderer, RenderContext& context) override;
    void Execute(Scene& scene, RenderContext& context, RenderFrameData& data) override;

    Ref<Framebuffer> GenerateAO(RenderContext& context, bool debugBentNormals = false);
    void DrawDebug(const Ref<Framebuffer>& ao);
    void OnGui() override;

    template <class Archive>
    void serialize(Archive& ar){
        ArchiveDumpNVP(ar, enable);
        ArchiveDumpNVP(ar, intensity);
        ArchiveDumpNVP(ar, radius);
        ArchiveDumpNVP(ar, bias);
        ArchiveDumpNVP(ar, publishGlobalAO);
        ArchiveDumpNVP(ar, compose);
        ArchiveDumpNVP(ar, useBentNormals);
        ArchiveDumpNVP(ar, resolutionMode);
        ArchiveDumpNVP(ar, upsampleMode);
    }

private:
    Ref<Material> aoPass;
    Ref<Texture2D> noise;
    std::vector<glm::vec4> ssaoKernel;
};

};