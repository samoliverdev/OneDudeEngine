#pragma once

#include "OD/Defines.h"
#include "OD/Animation/Clip.h"
#include "OD/Core/Math.h"
#include "OD/Scene/Scene.h"
#include "OD/RenderPipeline/ModelRendererComponent.h"

namespace OD{

// CPU-side playback state for the Chapter 15 animation-texture vertex path.
// The returned vector is packed as (current frame, next frame, blend, unused).
class OD_API GpuAnimator{
public:
    void Play(Clip* clip, unsigned int animationTextureWidth);
    void SetTime(float time);
    void Update(float deltaTime);

    Vector4 GetPerInstanceData() const;
    float GetTime() const { return currentTime; }
    Clip* GetClip() const { return clip; }
    bool Enabled() const { return enabled; }
    void Enabled(bool value) { enabled = value; }

    template<class Archive>
    void serialize(Archive& ar){
        ArchiveDumpNVP(ar, clipName);
        ArchiveDumpNVP(ar, textureWidth);
        ArchiveDumpNVP(ar, currentTime);
        ArchiveDumpNVP(ar, enabled);
        if constexpr(Archive::is_loading::value){
            clip = nullptr;
            currentFrame = nextFrame = 0;
            frameBlend = 0.0f;
        }
    }

private:
    friend struct GpuAnimatorSystem;
    friend struct AnimatorHybridSystem;
    void BindClip(Clip* inClip);
    static float AdjustTime(float time, float start, float end, bool looping);
    void UpdateFrameData();

    Clip* clip = nullptr;
    std::string clipName;
    unsigned int textureWidth = 0;
    float currentTime = 0.0f;
    unsigned int currentFrame = 0;
    unsigned int nextFrame = 0;
    float frameBlend = 0.0f;
    bool enabled = true;
};

struct OD_API GpuAnimatorSystem: public System{
    GpuAnimatorSystem();
    int Type() override;
    bool ExecuteAlways() override { return true; }
    void AnimationUpdate(Scene& scene) override;
};

void GpuAnimatorModuleInit();

}
