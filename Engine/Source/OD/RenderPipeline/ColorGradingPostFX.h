#pragma once
#include "RendererFeature.h"
#include "OD/Serialization/SerializationBase.h"
#include "OD/Serialization/CerealImGui.h"
#include <type_traits>

namespace OD{

class Material;

class OD_API ColorGradingFeature: public RendererFeatureBase<ColorGradingFeature>, RenderPass{
public:

    float postExposure = 0;
    float contrast = 0;
    Vector4 colorFilter = Vector4(1,1,1,1);
    float hueShift = 0;
    float saturation = 0;

    ColorGradingFeature();
    void AddRenderPasses(IRenderer& renderer, RenderContext& context) override;
    void Execute(Scene& scene, RenderContext& context, RenderFrameData& data) override;

    inline void OnGui() override {
        cereal::ImGuiArchive colorGradring;
        colorGradring(*this);
    }

    template <class Archive>
    void serialize(Archive& ar){
        if constexpr(std::is_same_v<Archive, cereal::ImGuiArchive>){
            ar.setOption("contrast", cereal::ImGuiArchive::Options(-100, 100, 1));
            cereal::ImGuiArchive::Options c;
            c.isColor = true;
            ar.setOption("colorFilter", c);
        }

        ArchiveDumpNVP(ar, enable);
        ArchiveDumpNVP(ar, postExposure);
        ArchiveDumpNVP(ar, contrast);
        ArchiveDumpNVP(ar, colorFilter);
        ArchiveDumpNVP(ar, hueShift);
        ArchiveDumpNVP(ar, saturation);

        contrast = math::clamp<float>(contrast, -100, 100);
        hueShift = math::clamp<float>(hueShift, -180, 180);
        saturation = math::clamp<float>(saturation, -100, 100);

        if constexpr(std::is_same_v<Archive, cereal::ImGuiArchive>){
            ar.CleanOptions();
        }
    }

private:
    Ref<Material> colorGradingPass;
};

}
