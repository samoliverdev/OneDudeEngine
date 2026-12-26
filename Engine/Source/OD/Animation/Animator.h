#pragma once
#include "OD/Defines.h"
#include "OD/Scene/System.h"
#include "OD/Serialization/SerializationBase.h"
#include "OD/Animation/CrossFadeController.h"

namespace OD{

struct MeshRendererComponent;
struct ModelRendererComponent;
struct SkinnedModelRendererComponent;
struct SkinnedMeshRendererComponent;

//TODO: Make Serializable
struct OD_API AnimatorComponent{
    friend struct AnimatorSystem;
    enum class LayerBlendMode {
        Override,
        // Preserve the clip's model-space rotation at each masked subtree root.
        // For upper-body attacks, include the spine and exclude the hips.
        SpineProxy
    };
    struct Layer{
        CrossFadeController controller;
        std::vector<unsigned char> mask;
        LayerBlendMode blendMode = LayerBlendMode::Override;
        bool blendIfClipIsNull = false;
    };

    void Play(ClipT* clip, int layer = 0);
    void FadeTo(ClipT* target, float fadeTime, int layer = 0);
    void PushLayer();
    void PopLayer();
    Layer& GetLayer(int layer);
    int LayerCount();

    struct AnimationLod{
        bool enabled = false;
        int mediumDistance = 15, farDistance = 40;
        int mediumFps = 30, farFps = 15;

        int UpdateRate(float distanceSquared) const;

        template<class Archive> void serialize(Archive& ar){
            ArchiveDumpNVP(ar, enabled);
            ArchiveDumpNVP(ar, mediumDistance);
            ArchiveDumpNVP(ar, farDistance);
            ArchiveDumpNVP(ar, mediumFps);
            ArchiveDumpNVP(ar, farFps);
        }
    } animationLod;

    bool HoldingLodPose() const { return enable && animationLod.enabled && holdingPose; }
    float PoseDeltaTime(float frameDt) const { return enable && animationLod.enabled ? frameDt + heldTime : frameDt; }
    inline bool Enable(){ return enable; }
    inline void Enable(bool v){ enable = v; }

    static void OnGui(Entity& e, Scene& scene);

    template <class Archive>
    void serialize(Archive & ar){
        ArchiveDumpNVP(ar, enable);
        ArchiveDumpNVP(ar, toPlay);

        ArchiveDumpNVP(ar, _toPlay);
        ArchiveDumpNVP(ar, testRootMotion);
        if constexpr(Archive::is_loading::value){
            animationLod = {};
            previousRate = -1;
            holdingPose = false;
            samplePhase = 0;
            heldTime = 0;
            pendingTime = 0;
        }
        ArchiveDumpNVP(ar, animationLod);
    }

private:
    bool SchedulePose(int rate, float dt);
    float samplePhase = 0;
    float heldTime = 0, pendingTime = 0;
    int previousRate = -1;
    bool holdingPose = false;
    std::vector<Layer> layers = {{}};
    int toPlay = -1;
    std::string _toPlay = "";
    bool testRootMotion = false;
    bool enable = true;
};

struct OD_API AnimatorSystem: public System{
    AnimatorSystem();
    //inline System* Clone(Scene* inScene) const override{ return new AnimatorSystem(inScene); }

    virtual int Type() override;
    virtual void Update(Scene& scene) override;
    virtual void AnimationUpdate(Scene& scene) override;

private:
    void Blend(AnimatorComponent::Layer& layer, Pose& in, Pose& toBlend);
    void HandlerAnimatorByModel(SkinnedModelRendererComponent& skinned, AnimatorComponent& anim);
    void HandlerAnimatorByMesh(SkinnedMeshRendererComponent& skinned, AnimatorComponent& anim);
};

void AnimatorModuleInit();

}
