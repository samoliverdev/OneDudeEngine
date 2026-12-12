#pragma once
#include "RendererFeature.h"
#include "OD/Serialization/SerializationBase.h"

namespace OD{

class Material;
class Framebuffer;
class Texture2D;

class OD_API SSGIFeature: public RendererFeatureBase<SSGIFeature>, RenderPass{
public:
    enum class ResolutionMode{Full, Half, Quarter};

    SSGIFeature();
    ~SSGIFeature();

    void AddRenderPasses(IRenderer& renderer, RenderContext& context) override;
    void Execute(Scene& scene, RenderContext& context, RenderFrameData& data) override;

    void OnGui() override;

    template <class Archive>
    void serialize(Archive& ar){
        ArchiveDumpNVP(ar, enable);
        
        ArchiveDumpNVP(ar, sampleRadius);
        ArchiveDumpNVP(ar, hitThickness);
        ArchiveDumpNVP(ar, sampleCount);
        ArchiveDumpNVP(ar, sliceCount);
        ArchiveDumpNVP(ar, backfaceLighting);
        ArchiveDumpNVP(ar, giIntensity);
        ArchiveDumpNVP(ar, aoIntensity);
        ArchiveDumpNVP(ar, useScreenSpaceSampling);
        ArchiveDumpNVP(ar, useLinearThickness);
        ArchiveDumpNVP(ar, debug);

        ArchiveDumpNVP(ar, resolutionMode);
        ArchiveDumpNVP(ar, useTemporalDenoise);

        ArchiveDumpNVP(ar, useSpatialDenoise);
        ArchiveDumpNVP(ar, denoiseMaxIterations);
    }

private:
    ResolutionMode resolutionMode = ResolutionMode::Half;
    bool useTemporalDenoise = true;
    bool useSpatialDenoise = false;

    Ref<Material> giPass;
    Ref<Material> giBlurPass;
    Ref<Material> giBlurPass2;
    Ref<Material> giComposePass;
    Ref<Material> blitPass;
    Ref<Material> giUpsamplePass;
    Ref<Texture2D> blueNoise;

    Ref<Material> giBlitPass;
    Ref<Material> giTemporalFilterPass;

    Ref<Framebuffer> giFinal = nullptr;
    Ref<Framebuffer> giA = nullptr;
    Ref<Framebuffer> giB = nullptr;
    Ref<Framebuffer> lowNormalDepth = nullptr;
    bool giStep = false;

    Ref<Framebuffer> giHistory = nullptr;
    Ref<Framebuffer> depthHistory = nullptr;

    Matrix4 lastView = Matrix4Identity;
    Matrix4 lastProj = Matrix4Identity;
    Matrix4 lastInvView = Matrix4Identity;
    Matrix4 lastInvProj = Matrix4Identity;

    float sampleRadius = 1;
    float hitThickness = 0.5f;
    float sampleCount = 4;
    float sliceCount = 4;
    float backfaceLighting = 0;
    float giIntensity = 1;
    float aoIntensity = 1;
    bool useScreenSpaceSampling = true; 
    bool useLinearThickness = false;

    int denoiseMaxIterations = 4;
    bool debug = false;

    int frameIndex = 0;
};

};