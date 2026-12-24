#include "OD/pch.h"
#include "ToneMappingPostFX.h"
#include "OD/Graphics/Graphics.h"
#include "OD/Graphics/Material.h"
#include "OD/Serialization/CerealImGui.h"
#include "RenderContext.h"
#include <algorithm>
#include <cmath>

namespace OD{

ToneMappingFeature::ToneMappingFeature(){
    enable = false;
    event = RenderPassEvent::PostProcess;
    priority = PassPriorityPost + 100; // Run after HDR post-processing, including bloom.
    copyPass = ResourceManager::Get().Create<Material>(ResourceManager::Get().LoadByPath<Shader>("Engine/Shaders/Blit"));
    toneMappingReinhardPass = ResourceManager::Get().Create<Material>(ResourceManager::Get().LoadByPath<Shader>("Engine/Shaders/ToneMappingReinhardPostFX"));
    toneMappingNeutralPass = ResourceManager::Get().Create<Material>(ResourceManager::Get().LoadByPath<Shader>("Engine/Shaders/ToneMappingNeutralPostFX"));
    toneMappingACESPass = ResourceManager::Get().Create<Material>(ResourceManager::Get().LoadByPath<Shader>("Engine/Shaders/ToneMappingACESPostFX"));
    toneMappingAgXPass = ResourceManager::Get().Create<Material>(ResourceManager::Get().LoadByPath<Shader>("Engine/Shaders/ToneMappingAgXPostFX"));
}

void ToneMappingFeature::AddRenderPasses(IRenderer& renderer, RenderContext& context){
    renderer.AddPass(this);
}

void ToneMappingFeature::Execute(Scene& scene, RenderContext& context, RenderFrameData& data){
    Ref<Material> pass = copyPass;
    if(mode == Mode::Neutral) pass = toneMappingNeutralPass;
    if(mode == Mode::Reinhard) pass = toneMappingReinhardPass;
    if(mode == Mode::ACES) pass = toneMappingACESPass;
        
    if(mode == Mode::Reinhard){
        toneMappingReinhardPass->SetFloat("exposure", exposure);
    }
    if(mode == Mode::AgX){
        constexpr float inputMidGrey = 0.18f;
        const float contrast = std::clamp(agxContrast, 0.5f, 3.0f);
        const float midGrey = std::clamp(agxMidGrey, 0.10f, 0.30f);
        const float toe = std::pow(inputMidGrey, contrast) * (1.0f - midGrey) / midGrey;
        const float slope = contrast * midGrey * (1.0f - midGrey) / inputMidGrey;
        toneMappingAgXPass->SetVector4("agxCurve", Vector4(contrast, midGrey, toe, slope));
        pass = toneMappingAgXPass;
    }

    //Graphics::DrawQuadPostProcessing(src, dst, *pass);
    Graphics::BeginFramebuffer(*data.dst);
    pass->SetTexture("mainTex", data.src, 0);
    Graphics::DrawFullScreenQuad(*pass, Matrix4Identity);
    Graphics::EndFramebuffer();
}

void ToneMappingFeature::OnGui(){
    cereal::ImGuiArchive ar;
    ArchiveDumpNVP(ar, enable);
    ArchiveDumpNVP(ar, mode);
    if(mode == Mode::AgX){
        ImGui::SliderFloat("Contrast", &agxContrast, 0.5f, 3.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("Mid Grey", &agxMidGrey, 0.10f, 0.30f, "%.3f", ImGuiSliderFlags_AlwaysClamp);
    }else{
        ArchiveDumpNVP(ar, exposure);
    }
}

}
