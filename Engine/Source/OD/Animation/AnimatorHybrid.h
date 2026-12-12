#pragma once

#include "GpuAnimationBaker.h"
#include "GpuAnimator.h"

namespace OD{

// Shared by characters playing the same baked clip.
struct OD_API AnimatorHybridClip{
    explicit AnimatorHybridClip(Ref<Clip> clip, unsigned int atlasSlot = 0);
    unsigned int slot;

    Ref<Clip> source;
    Clip clamped;
};

class OD_API AnimatorHybrid{
public:
    enum class Backend { CPU, GPU };

    void Play(Ref<AnimatorHybridClip> clip, unsigned int textureWidth = GpuAnimationBaker::DefaultTextureWidth);
    void CrossFade(Ref<AnimatorHybridClip> target, float seconds);
    void SetTime(float time) { playback.SetTime(time); }
    void SetBackend(Backend value) { backend = value; }
    Backend GetBackend() const { return backend; }

    template<class Archive> void serialize(Archive& ar){
        ArchiveDumpNVP(ar, playback);
        ArchiveDumpNVP(ar, backend);
        if constexpr(Archive::is_loading::value){
            clip = outgoing = nullptr;
        }
    }

private:
    friend struct AnimatorHybridSystem;
    GpuAnimator playback;
    Ref<AnimatorHybridClip> clip;
    Ref<AnimatorHybridClip> outgoing;
    Backend backend = Backend::GPU;
};

struct OD_API AnimatorHybridSystem: public System{
    AnimatorHybridSystem();
    int Type() override;
    bool ExecuteAlways() override { return true; }
    void AnimationUpdate(Scene& scene) override;
};

void AnimatorHybridModuleInit();

}
