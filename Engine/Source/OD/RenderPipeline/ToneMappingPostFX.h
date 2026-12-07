#pragma once
#include "RendererFeature.h"
#include "OD/Base.h"
#include "OD/Serialization/SerializationCore.h"

namespace OD{

class Material;

class OD_API ToneMappingFeature: public RendererFeatureBase<ToneMappingFeature>, RenderPass{
public:
    enum class Mode{ None = -1, ACES, Neutral, Reinhard, AgX };

    Mode mode = Mode::None;
    float exposure = 1;
    float agxContrast = 1.193f;
    float agxMidGrey = 0.18f;

    ToneMappingFeature();
    void AddRenderPasses(IRenderer& renderer, RenderContext& context) override;
    void Execute(Scene& scene, RenderContext& context, RenderFrameData& data) override;
    void OnGui() override;

    template <class Archive>
    void serialize(Archive& ar){
        ArchiveDump(ar, CEREAL_NVP(enable));
        ArchiveDump(ar, CEREAL_NVP(mode));
        ArchiveDump(ar, CEREAL_NVP(exposure));
        ArchiveDump(ar, CEREAL_NVP(agxContrast));
        ArchiveDump(ar, CEREAL_NVP(agxMidGrey));
    }

private:
    Ref<Material> copyPass;
    Ref<Material> toneMappingReinhardPass;
    Ref<Material> toneMappingNeutralPass;
    Ref<Material> toneMappingACESPass;
    Ref<Material> toneMappingAgXPass;
};

}

/*namespace cereal{
    template <class Archive> inline
    std::string save_minimal(const Archive&, const OD::ToneMappingPostFX::Mode& t){
        return std::string(magic_enum::enum_name(t));
    }

    template <class Archive> inline
    void load_minimal(const Archive&, OD::ToneMappingPostFX::Mode& t, const std::string& value){
        t = magic_enum::enum_cast<OD::ToneMappingPostFX::Mode>(value).value_or(OD::ToneMappingPostFX::Mode::None);
    }
}*/
