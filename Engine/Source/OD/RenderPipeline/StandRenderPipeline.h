#pragma once
#include "OD/Defines.h"
#include "OD/Scene/Scene.h"
#include "OD/Scene/BaseRenderPipeline.h"
#include "OD/Graphics/Culling.h"
#include "OD/Graphics/Graphics.h"
#include "GpuDrivenRenderer.h"
#include "RendererList.h"
#include "RendererFeature.h"
#include "RenderContext.h"
#include "CpuOcclusionCulling.h"
#include "EnvironmentComponent.h"
#include "PostFX.h"

#define UseAsGlobal 1

namespace OD{

class ComputeShader;
class Framebuffer;
struct LightComponent;
class Mesh;
class Material;
class RenderContex;
struct EnvironmentComponent;

class OD_API PostFXTest: public PostFX{
public:
    PostFXTest(int option);
    void OnRenderImage(Ref<Framebuffer>& src, Ref<Framebuffer>& dst, RenderContext& context) override;

private:
    int _option;
    Ref<Material> _ppShader;
};

class OD_API GamaCorrectionPP: public PostFX{
public:
    GamaCorrectionPP();
    void OnRenderImage(Ref<Framebuffer>& src, Ref<Framebuffer>& dst, RenderContext& context) override;

private:
    Ref<Material> gamaCorrection = nullptr;
};

class OD_API GamaCorrectionPass: public RenderPass{
public:
    GamaCorrectionPass();
    void Execute(Scene& scene, RenderContext& context, RenderFrameData& data) override;

private:
    Ref<Material> gamaCorrection = nullptr;
};

enum class ShadowTextureSize{
    _256 = 256, _512 = 512, _1024 = 1024,
    _2048 = 2048, _4096 = 4096, _8192 = 8192
};

struct OD_API ShadowSettings{
    float maxDistance = 500.0f; //[Min(0.001f)]
	float distanceFade = 0.1f; //[Range(0.001f, 1f)]

    /*enum class FilterMode{
		PCF2x2, PCF3x3, PCF5x5, PCF7x7
	};*/

    struct Directional{
        ShadowTextureSize altasSize;
        //FilterMode filter = FilterMode::PCF2x2;

        int cascadeCount = 4; 
        float cascadeRatio1 = 0.1f;
        float cascadeRatio2 = 0.25f;
        float cascadeRatio3 = 0.5f;
        float cascadeRatio4 = 1.0f;

		float cascadeFade = 0.1f; //[Range(0.001f, 1f)]
        float shadowBias = 0.001f;
    };

    struct Other{
        ShadowTextureSize altasSize;
        //FilterMode filter = FilterMode::PCF2x2;
    };

    Directional directional{ShadowTextureSize::_2048};
    Other other{ShadowTextureSize::_2048};
};

/*class OD_API IRenderPass{
public:
    virtual ~IRenderPass(){}
    virtual void OnRender(Scene& scene, const Camera& cam){}
};

enum class RenderStage{
    UI = 0,
    Count = 1
};

struct OD_API RenderStagePasses{
    std::vector<IRenderPass*> renderPass[(int)RenderStage::Count];
};*/

class OD_API Shadows{
    friend class Lighting;
public:
    Scene* scene;
    RendererFeatureContext* passCtx;

    Shadows();
    ~Shadows();

    void Setup(RenderContext* context, ShadowSettings settings, Camera cam);
    void AddRunComputeRenderList();
    void AddRenderData(RenderData& data);
    void Render(GpuDrivenRenderer* indirect = nullptr);
    const Ref<Material>& GetDefaultShadowMaterial() const { return shadowPass; }

    Vector2 ReserveDirectionalShadows(const LightComponent& light, const Transform& trans);
    Vector4 ReserveOtherShadows(const LightComponent& light, const Transform& trans);
    
    //inline Ref<Framebuffer> GetDirectionalShadowAtlas(){ return directionalShadowAtlas; };
    //inline Ref<Framebuffer> GetOtherShadowAtlas(){ return otherShadowAtlas; };

    void DrawCascadeFrustums();

    void Clear();

private:
    void RenderDirectionalShadows();
    void RenderOtherShadows();
    void RenderSpotShadows(int index, int split, int tileSize);
    void RenderPointShadows(int index, int split, int tileSize);

    std::vector<float> shadowCascadeLevels;

    RenderContext* context;
    ShadowSettings settings;
    Camera cam;
    ShadowDrawingSettings drawSettings;

    //inline static const int maxShadowedDirectionalLightCount = 1; //2;
    //inline static const int maxShadowedOtherLightCount = 6*3;
    //inline static const int maxCascades = 4;
    
    int shadowedDirectionalLightCount;
    int shadowedOtherLightCount;

    
    Ref<Material> shadowPass;
    GpuDrivenRenderer* indirectShadows = nullptr;

    RendererList shadowDirectionalLightsBuffers[MAX_SHADOWED_DIRECTIONAL_LIGHT_COUNT * MAX_CASCADE_COUNT];
    ShadowSplitData shadowDirectionalLightsSplits[MAX_SHADOWED_DIRECTIONAL_LIGHT_COUNT * MAX_CASCADE_COUNT];

    RendererList shadowOtherLightsBuffers[MAX_SHADOWED_OTHER_LIGHT_COUNT];
    ShadowSplitData shadowOtherLightsSplits[MAX_SHADOWED_OTHER_LIGHT_COUNT];

    inline static const char* dirShadowAtlasId = "_DirectionalShadowAtlas";
    inline static const char* dirShadowMatricesId = "_DirectionalShadowMatrices";
    inline static const char* cascadeCountId = "_CascadeCount";
	inline static const char* cascadeCullingSpheresId = "_CascadeCullingSpheres";
    inline static const char* shadowDistanceId = "_ShadowDistance";
    inline static const char* shadowAtlasSizeId = "_ShadowAtlasSize";
    inline static const char* shadowDistanceFadeId = "_ShadowDistanceFade";

	inline static Matrix4 dirShadowMatrices[MAX_SHADOWED_DIRECTIONAL_LIGHT_COUNT * MAX_CASCADE_COUNT];
    inline static float cascadeCullingSpheres[MAX_CASCADE_COUNT];

    inline static const char* otherShadowAltasId = "_OtherShadowAtlas";
    inline static const char* otherShadowMatricesId = "_OtherShadowMatrices";

    inline static Matrix4 otherShadowMatrices[MAX_SHADOWED_OTHER_LIGHT_COUNT];

    struct ShadowedOtherLight{
        int visibleLightIndex;
        float slopeScaleBias;
        float normalBias;
        bool isPoint;
    };

    inline static ShadowedOtherLight shadowedOtherLights[MAX_SHADOWED_OTHER_LIGHT_COUNT]; 
};

class OD_API Lighting{
    friend class CameraRenderer;
public:
    Scene* scene;
    RendererFeatureContext* passCtx;

    void Setup(RenderContext* context, Shadows* shadow, ShadowSettings shadowSettings, EnvironmentSettings inEnvironmentSettings);
	void SetupDirectionalLight();
    void UpdateGlobalShaders();

    Vector3 mainDirectionalLightDir = Vector3Zero;

private:
    RenderContext* context;
    Shadows* shadows;
    EnvironmentSettings environmentSettings;

    int curDirLightsCount;
    int curOtherLightsCount;

    inline static const int maxDirLightCount = 4;
    inline static const int maxOtherLightCount = 64;

    inline static const char* ambientLightId = "_AmbientLight";

    inline static const char* dirLightCountId = "_DirectionalLightCount";       
    inline static const char* dirLightColorsId = "_DirectionalLightColors";
	inline static const char* dirLightDirectionsId = "_DirectionalLightDirections";
    inline static const char* dirLightShadowDataId = "_DirectionalLightShadowData";

    inline static Vector4 dirLightColors[maxDirLightCount];
	inline static Vector4 dirLightDirections[maxDirLightCount];
    inline static Vector4 dirLightShadowData[maxDirLightCount];

    inline static const char* otherLightCountId = "_OtherLightCount";
    inline static const char* otherLightColorsId = "_OtherLightColors";
    inline static const char* otherLightPositionsId = "_OtherLightPositions";
    inline static const char* otherLightDirectionId = "_OtherLightDirections";
    inline static const char* otherLightSpotAnglesId = "_OtherLightSpotAngles";
    inline static const char* otherLightShadowDataId = "_OtherLightShadowData";

    inline static Vector4 otherLightColors[maxOtherLightCount];
	inline static Vector4 otherLightPositions[maxOtherLightCount];
    inline static Vector4 otherLightDirections[maxOtherLightCount];
    inline static Vector4 otherLightSpotAngles[maxOtherLightCount];
    inline static Vector4 otherLightShadowData[maxOtherLightCount];
};

class OD_API CameraRenderer{
public:
    Scene* scene;
    RendererFeatureContext* passCtx;

    Camera camera;
    CameraRenderPass pass;
    //RenderStagePasses* renderStagePasses;
    RenderContext* context;
    RenderingPath renderingPath;

    enum class Type{
        Forward,
        Deferred,
        EntityIdDraw
    };
    
    CameraRenderer();
    ~CameraRenderer();
    void Render(Camera cam, RenderContext* renderContext, ShadowSettings shadowSettings, EnvironmentSettings& environmentSettings, RenderingPath renderingPath = RenderingPath::Forward);
    inline Lighting& GetLighting(){ return lighting; }
    inline Shadows& GetShadows(){ return shadows; }

    void RenderEntityIds(Camera cam, RenderContext* renderContext);

    void RenderPassNew(CameraRenderPass& pass, RenderContext* renderContext, ShadowSettings shadowSettings, EnvironmentSettings& environmentSettings);

private:
    Shadows shadows;
    Lighting lighting;
    GpuDrivenRenderer gpuDrivenRenderer;
    struct CameraOccluder{
        Mesh* mesh;
        Material* material;
        Matrix4 model;
    };
    std::vector<CameraOccluder> cameraOccluders;
    Ref<Framebuffer> occluderDepth;
    Ref<Mesh> occluderBoxMesh;
    void RasterizeGpuOccluders();
    friend class StandRenderPipeline;

    RendererList opaqueDrawTarget;
    DrawingSettings opaqueDrawSettings;

    RendererList opaqueForwardOnlyDrawTarget;
    DrawingSettings opaqueForwardOnlyDrawSettings;

    RendererList blendDrawTarget;
    DrawingSettings blendDrawSettings;

    RendererList decalDrawTarget;
    DrawingSettings decalDrawSettings;

    RendererList entityIdDrawTarget;
    DrawingSettings entityIdDrawSettings;

    Ref<Material> blitPass;

    //PostFXTest* postFXTest;

    Ref<Material> cubemapSkyMaterial = nullptr;
    Ref<Texture2D> brdfLUT = nullptr;
    Ref<Mesh> cubeMesh = nullptr;

    Ref<Mesh> spriteMesh = nullptr;
    Ref<Material> spriteMaterial = nullptr;

    Ref<Font> font = nullptr;
    Ref<Material> fontMaterial = nullptr;
    
    GamaCorrectionPP* gamaCorrectionPP = nullptr;
    GamaCorrectionPass gamaCorrectionPass;

    void RunRenderDataLoop(int lodBiasPercent);
    std::unique_ptr<CpuOcclusionCulling> cpuOcclusion;
    CpuOcclusionCulling* BeginCpuOcclusion();
    void AddRenderData(RenderData& data, Type type, const Frustum& frustum, const CpuOcclusionCulling* occlusion = nullptr, bool gpuOwnsOpaque = false);
    void RenderVisibleGeometry(EnvironmentSettings& environmentSettings);
    void RenderVisibleGeometryNew(EnvironmentSettings& environmentSettings);
    void RenderSprites();
    void RenderUI();
    void Draw3DText();
    
    std::vector<PostFX*> GetPostFXs(EnvironmentSettings& environmentSettings);
};

class OD_API StandRenderPipelineGlobalData: public System{
public:
    Ref<RenderContext> context = CreateRef<RenderContext>();
};

class OD_API StandRenderPipeline: public BaseRenderPipeline{
public:
    StandRenderPipeline(){ name = "StandRenderPipeline"; }

    void OnInit(Scene& scene) override;
    void OnEnd(Scene& scene) override;
    //~StandRenderPipeline(){}
    //System* Clone(Scene* inScene) const override;

    void SetOverrideFrameBuffer(Ref<Framebuffer> out) override;
    void SetOverrideCamera(Camera* cam, const Transform& trans) override;
    const Camera* GetOverrideCamera() const { return overrideCamera; }
    Ref<Framebuffer> FinalColor() override;

    inline bool ExecuteAlways() override { return true; }

    int Type() override { return SystemType::Renderer | SystemType::Stand | SystemType::Late; }
    void Update(Scene& scene) override;
    void LateUpdate(Scene& scene) override;
    void Render(Scene& scene) override;
    void RenderNew(Scene& scene);

    void OnDrawGizmos(Scene& scene, Camera& cam) override;
    void OnDrawGizmosSelected(Scene& scene, Camera& cam, Entity entity) override;

    int ReadEntityId(int x, int y) override;

    inline CameraRenderer& GetCameraRenderer(){ return cameraRenderer; }
    //inline RenderStagePasses& GetRenderStagePasses(){ return renderStagePasses; }

    void SaveScreenshot(const std::string& filename);
    void SaveScreenshot(Ref<Framebuffer>& framebuffer, const std::string& filename);

    int ExecutionSortPriority(SystemType type) override; 
    
    inline void AddFeature(RendererFeature* f){
        localFeatures.push_back(f);
    }

    inline void SetNewContext(Ref<RenderContext> ctx){ renderContext = ctx; }
    void SetDefaultAmbientLight(Color ambient){ defaultEnvironmentSettings.ambient = ambient; }

private:
    ShadowSettings shadow;

    Ref<RenderContext> renderContext = nullptr;
    CameraRenderer cameraRenderer;
    RendererFeatureContext passCtx;
    //EnvironmentSettings environmentSettings;

    EnvironmentSettings defaultEnvironmentSettings;

    Camera* overrideCamera = nullptr;
    Transform overrideCameraTrans;

    //RenderStagePasses renderStagePasses;
    //std::vector<Ref<IRenderFeature>> renderFeatures;

    std::vector<CameraRenderPass> camPasses;
    std::vector<RendererFeature*> localFeatures;
    std::vector<RendererFeature*> cachedFeatures;

    void SetupFeatures(EnvironmentComponent& env);
};

void StandRenderPipelineModuleInit();

}
