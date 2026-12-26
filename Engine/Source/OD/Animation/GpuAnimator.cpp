#include "OD/pch.h"
#include "GpuAnimator.h"
#include "OD/Animation/Clip.h"
#include "OD/RenderPipeline/ModelRendererComponent.h"
#include "OD/Core/Application.h"
#include "OD/Scene/SceneManager.h"
#include "OD/Scene/SceneManagerRegistration.h"
#include <algorithm>
#include <cmath>

namespace OD{

void GpuAnimator::Play(Clip* inClip, unsigned int animationTextureWidth, unsigned int atlasSlot){
    outgoing = nullptr;
    slot = atlasSlot;
    clip = inClip;
    textureWidth = animationTextureWidth;
    clipName = clip != nullptr ? clip->GetName() : std::string{};
    currentTime = clip != nullptr ? clip->GetStartTime() : 0.0f;
}

void GpuAnimator::BindClip(Clip* inClip){
    clip = inClip;
    if(clip == nullptr) return;
    if(textureWidth < 2) textureWidth = 512;
    if(clipName.empty()) clipName = clip->GetName();
    currentTime = AdjustTime(currentTime, clip->GetStartTime(), clip->GetEndTime(), clip->GetLooping());
}

void GpuAnimator::SetTime(float time){
    if(clip == nullptr) return;
    currentTime = AdjustTime(time, clip->GetStartTime(), clip->GetEndTime(), clip->GetLooping());
}

float GpuAnimator::AdjustTime(float time, float start, float end, bool looping){
    if(end <= start) return start;
    if(looping){
        time = std::fmod(time - start, end - start);
        if(time < 0.0f) time += end - start;
        return time + start;
    }
    return std::clamp(time, start, end);
}

void GpuAnimator::Update(float deltaTime){
    if(!enabled || clip == nullptr || textureWidth < 2) return;

    const float start = clip->GetStartTime();
    const float end = clip->GetEndTime();
    currentTime = AdjustTime(currentTime + deltaTime, start, end, clip->GetLooping());
    if(outgoing){
        outgoingTime = AdjustTime(outgoingTime + deltaTime, outgoing->GetStartTime(),
            outgoing->GetEndTime(), outgoing->GetLooping());
        fadeWeight = std::clamp(fadeWeight + deltaTime * fadeRate, 0.0f, 1.0f);
        if(fadeWeight >= 1.0f) outgoing = nullptr;
    }
}

void GpuAnimator::CrossFade(Clip* target, float seconds, unsigned int atlasSlot){
    if(!clip || !target || seconds <= 0.0f){
        Play(target, textureWidth, atlasSlot);
        return;
    }
    if(target == clip && atlasSlot == slot) return;

    // Reverse an interrupted transition without restarting either clock.
    const bool reverse = outgoing == target && outgoingSlot == atlasSlot;
    const float start = reverse ? outgoingTime : target->GetStartTime();
    fadeWeight = reverse ? 1.0f - fadeWeight : 0.0f;
    fadeRate = 1.0f / seconds;
    outgoing = clip;
    outgoingSlot = slot;
    outgoingTime = currentTime;
    clip = target;
    slot = atlasSlot;
    clipName = clip->GetName();
    currentTime = start;
    if(fadeWeight >= 1.0f) outgoing = nullptr;
}

unsigned int GpuAnimator::Frame(Clip& animation, float time) const{
    const float duration = animation.GetDuration();
    if(duration <= 0.0f) return 0;
    const float t = std::clamp((time - animation.GetStartTime()) / duration, 0.0f, 1.0f);
    return static_cast<unsigned int>(t * float(textureWidth - 1) + 0.5f);
}

Vector4 GpuAnimator::GetPerInstanceData() const{
    if(!clip || textureWidth < 2) return Vector4(0.0f);
    const float frame = float(slot * textureWidth + Frame(*clip, currentTime));
    if(!outgoing) return Vector4(frame, frame, 0.0f, 0.0f);
    const float source = float(outgoingSlot * textureWidth + Frame(*outgoing, outgoingTime));
    return Vector4(source, frame, fadeWeight, 0.0f);
}

GpuAnimatorSystem::GpuAnimatorSystem(){
    name = "GpuAnimatorSystem";
}

int GpuAnimatorSystem::Type(){
    return SystemType::Stand | SystemType::Animation;
}

void GpuAnimatorSystem::AnimationUpdate(Scene& scene){
    const float deltaTime = Application::DeltaTime();
    const bool playing = scene.Running();
    auto view = scene.GetRegistry().view<GpuAnimator, ModelRendererComponent>();
    for(auto [entity, animator, renderer]: view.each()){
        if(animator.GetClip() == nullptr){
            Ref<Model> model = renderer.GetModel();
            if(model != nullptr){
                Ref<ClipT> clip = animator.clipName.empty() ? Ref<ClipT>{} : model->FindClipByName(animator.clipName);
                if(clip == nullptr && animator.clipName.empty() && !model->animationClips.empty()){
                    clip = model->animationClips.front();
                }
                if(clip != nullptr) animator.BindClip(clip.get());
            }
        }

        if(playing) animator.Update(deltaTime);
        renderer.customData = animator.GetPerInstanceData();
        renderer.useCustomData = true;
    }
}

void GpuAnimatorModuleInit(){
    SceneManager::Get().RegisterCoreComponent<GpuAnimator>("GpuAnimator", "Animation");
    SceneManager::Get().RegisterSystem<GpuAnimatorSystem>("GpuAnimatorSystem");
}

}
