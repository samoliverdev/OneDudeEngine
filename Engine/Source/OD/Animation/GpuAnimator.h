#pragma once

#include "OD/Defines.h"
#include "OD/Animation/ClipFwd.h"
#include "OD/Core/MathFwd.h"
#include "OD/Scene/System.h"
#include "OD/Serialization/SerializationBase.h"

namespace OD{

// CPU-side playback state for the Chapter 15 animation-texture vertex path.
// Atlas slots have equal widths. Keep both clips alive throughout a fade.
class OD_API GpuAnimator{
public:
    void Play(Clip* clip, unsigned int animationTextureWidth, unsigned int atlasSlot = 0);
    void CrossFade(Clip* target, float seconds, unsigned int atlasSlot);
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
        ArchiveDumpNVP(ar, slot);
        ArchiveDumpNVP(ar, currentTime);
        ArchiveDumpNVP(ar, enabled);
        if constexpr(Archive::is_loading::value){
            clip = nullptr;
            outgoing = nullptr;
        }
    }

private:
    friend struct GpuAnimatorSystem;
    friend struct AnimatorHybridSystem;
    friend class AnimatorHybrid;
    void BindClip(Clip* inClip);
    static float AdjustTime(float time, float start, float end, bool looping);
    unsigned int Frame(Clip& animation, float time) const;

    Clip* clip = nullptr;
    std::string clipName;
    unsigned int textureWidth = 0;
    float currentTime = 0.0f;
    unsigned int slot = 0;
    Clip* outgoing = nullptr;
    unsigned int outgoingSlot = 0;
    float outgoingTime = 0.0f;
    float fadeWeight = 0.0f;
    float fadeRate = 0.0f;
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
