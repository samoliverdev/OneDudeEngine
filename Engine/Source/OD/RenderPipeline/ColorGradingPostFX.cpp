#include "OD/pch.h"
#include "ColorGradingPostFX.h"
#include "OD/Graphics/Graphics.h"
#include "OD/Graphics/Material.h"
#include "OD/Graphics/Shader.h"
#include "RenderContext.h"

namespace OD{

ColorGradingFeature::ColorGradingFeature(){
    enable = false;
    event = RenderPassEvent::PostProcess;
    colorGradingPass = ResourceManager::Get().Create<Material>(ResourceManager::Get().LoadByPath<Shader>("Engine/Shaders/ColorGradingPostFX"));
    Assert(colorGradingPass != nullptr);
}

void ColorGradingFeature::AddRenderPasses(IRenderer& renderer, RenderContext& context){
    renderer.AddPass(this);
}

void ColorGradingFeature::Execute(Scene& scene, RenderContext& context, RenderFrameData& data){
    colorGradingPass->SetVector4("_ColorAdjustments", Vector4(
        math::pow(2.0f, postExposure),
        contrast * 0.01f + 1.0f,
        hueShift * (1.0f / 360.0f),
        saturation * 0.01f + 1.0f
    ));
    colorGradingPass->SetVector4("_ColorFilter", colorFilter);

    //Graphics::DrawQuadPostProcessing(src, dst, *colorGradingPass);
    Graphics::BeginFramebuffer(*data.dst);
    colorGradingPass->SetTexture("mainTex", data.src, 0);
    Graphics::DrawFullScreenQuad(*colorGradingPass, Matrix4Identity);
    Graphics::EndFramebuffer();
}

}