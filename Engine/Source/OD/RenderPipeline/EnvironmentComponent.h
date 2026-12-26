#pragma once
#include "OD/Defines.h"
#include "OD/Scene/SceneFwd.h"
#include "OD/Serialization/SerializationBase.h"
#include "ToneMappingPostFX.h"
#include "ColorGradingPostFX.h"
#include "BloomPostFX.h"
#include "SSAOPostFX.h"
#include "SSGIPostFX.h"
#include "RendererFeature.h"

namespace OD{

class Framebuffer;
class Material;
class Cubemap;

enum class ShadowQuality{ VeryLow = 0, Low, Median, High, VeryHigh, Ultra };
//enum class AntiAliasing{ None, MSAA };
//enum class MSAAQuality{ MSAA_2, MSAA_4, MSAA_8 };

enum class EnvironmentSky{
    Cubemap, Color, CustomMaterial, None
};

enum class EnvironmentLight{
    SkyCubemap, Color
};

struct OD_API EnvironmentSettings{
    EnvironmentSky environmentSky = EnvironmentSky::Cubemap;
    EnvironmentLight environmentLight = EnvironmentLight::Color;

    Color ambient = {0.1f, 0.1f, 0.1f, 1};
    Color cleanColor = {0.5f, 0.1f, 0.8f, 1};
    Ref<Material> skyCustomMaterial = nullptr;
    Ref<Cubemap> skyCubemap = nullptr;
    Ref<Cubemap> skyIrradianceMap = nullptr;
    Ref<Cubemap> skyPrefilterMap = nullptr;

    Ref<Framebuffer> skyIrradianceMapF = nullptr;
    Ref<Framebuffer> skyPrefilterMapF = nullptr;

    float skyLightIntensity = 1;
    float environmentReflectionIntensity = 1.0f;
    // Stored in hundredths so inspector multipliers round-trip exactly.
    int lodBiasPercent = 100;

    ShadowQuality directionalshadowQuality = ShadowQuality::High;
    ShadowQuality othershadowQuality = ShadowQuality::Median;
    std::array<float, 4> directinalShadowCascade = {0.1f, 0.25f, 0.5f, 1.0f};

    float shadowDistance = 150;
    float shadowBias = 0.00001f;
    //bool shadowBackFaceRender = true;
    //AntiAliasing antiAliasing;
    //MSAAQuality msaaQuality = MSAAQuality::MSAA_4;

    bool enableSpecularOcclusion = false;
    bool enableSSS = false;
    float sssSurfaceThickness = 0.005f;
    float sssBilinearThreshold = 0.02f;
    float sssShadowContrast = 4;

    ToneMappingFeature toneMapping = {}; //CreateRef<ToneMappingFeature>();
    ColorGradingFeature colorGrading = {}; //CreateRef<ColorGradingFeature>();
    BloomFeature bloom = {}; //CreateRef<BloomFeature>();
    SSAOFeature ssao = {}; //CreateRef<SSAOFeature>();
    SSGIFeature ssgi = {}; //CreateRef<SSGIFeature>();

    //std::vector<Ref<PostFX>> customPostPrecessings;
    
    template <class Archive>
    void serialize(Archive& ar){
        ArchiveDumpNVP(ar, environmentSky);
        ArchiveDumpNVP(ar, environmentLight);
        ArchiveDumpNVP(ar, environmentReflectionIntensity);
        ArchiveDumpNVP(ar, ambient);
        ArchiveDumpNVP(ar, cleanColor);
        ArchiveDumpNVP(ar, directionalshadowQuality);
        ArchiveDumpNVP(ar, othershadowQuality);
        ArchiveDumpNVP(ar, directinalShadowCascade);
        ArchiveDumpNVP(ar, shadowDistance);
        ArchiveDumpNVP(ar, shadowBias);

        ArchiveDumpNVP(ar, enableSpecularOcclusion);
        ArchiveDumpNVP(ar, enableSSS);
        ArchiveDumpNVP(ar, sssSurfaceThickness);
        ArchiveDumpNVP(ar, sssBilinearThreshold);
        ArchiveDumpNVP(ar, sssShadowContrast);

        ArchiveDumpNVP(ar, toneMapping);
        ArchiveDumpNVP(ar, colorGrading);
        ArchiveDumpNVP(ar, bloom);
        ArchiveDumpNVP(ar, ssao);
        ArchiveDumpNVP(ar, ssgi);

        ResourceRefSerialize<Material> skyCustomMaterial_(skyCustomMaterial);
        ArchiveDumpNamed(ar, "skyCustomMaterial", skyCustomMaterial_);

        ResourceRefSerialize<Cubemap> skyCubemap_(skyCubemap);
        ArchiveDumpNamed(ar, "skyCubemap", skyCubemap_);
        if constexpr(Archive::is_loading::value) lodBiasPercent = 100;
        ArchiveDumpNVP(ar, lodBiasPercent);
    }

    //bool hasInited = false;

    EnvironmentSettings();
};

struct OD_API EnvironmentComponent{
    friend class StandRenderPipeline;

    EnvironmentSettings settings;
    RendererFeatures features;

    static void OnGui(Entity& e, Scene& scene);

    template <class Archive>
    void serialize(Archive& ar){
        ArchiveDumpNVP(ar, settings);
        ArchiveDumpNVP(ar, features);
    }

    EnvironmentComponent(){
        /*settings.skyCubemap = Cubemap::CreateFromFile(
            "Engine/Textures/Skybox/right.jpg",
            "Engine/Textures/Skybox/left.jpg",
            "Engine/Textures/Skybox/top.jpg",
            "Engine/Textures/Skybox/bottom.jpg",
            "Engine/Textures/Skybox/front.jpg",
            "Engine/Textures/Skybox/back.jpg"
        );
        
        settings.skyIrradianceMap = Cubemap::CreateIrradianceMapFromCubeMap(settings.skyCubemap);
        settings.skyPrefilterMap = Cubemap::CreatePrefilterMapFromCubeMap(settings.skyCubemap);

        Assert(settings.skyCubemap != nullptr);

        settings.skyCustomMaterial = CreateRef<Material>();
        settings.skyCustomMaterial->SetShader(AssetManager::Get().LoadAsset<Shader>("Engine/Shaders/SkyboxCubemap.glsl"));
        //settings.sky->SetShader(AssetManager::Get().LoadShaderFromFile("res/Builtins/Shaders/SkyboxGradient.glsl"));
        settings.skyCustomMaterial->SetCubemap("mainTex", settings.skyCubemap);*/
    }
};


}
