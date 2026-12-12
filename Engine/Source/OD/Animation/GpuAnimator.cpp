#include "OD/pch.h"
#include "GpuAnimator.h"
#include "OD/Core/Application.h"
#include "OD/Scene/SceneManager.h"
#include "OD/Scene/SceneManagerRegistration.h"
#include <algorithm>
#include <cmath>

namespace OD{

void GpuAnimator::Play(Clip* inClip, unsigned int animationTextureWidth){
    clip = inClip;
    textureWidth = animationTextureWidth;
    clipName = clip != nullptr ? clip->GetName() : std::string{};
    currentTime = clip != nullptr ? clip->GetStartTime() : 0.0f;
    UpdateFrameData();
}

void GpuAnimator::BindClip(Clip* inClip){
    clip = inClip;
    if(clip == nullptr) return;
    if(textureWidth < 2) textureWidth = 512;
    if(clipName.empty()) clipName = clip->GetName();
    currentTime = AdjustTime(currentTime, clip->GetStartTime(), clip->GetEndTime(), clip->GetLooping());
    UpdateFrameData();
}

void GpuAnimator::SetTime(float time){
    if(clip == nullptr) return;
    currentTime = AdjustTime(time, clip->GetStartTime(), clip->GetEndTime(), clip->GetLooping());
    UpdateFrameData();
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
    UpdateFrameData();
}

void GpuAnimator::UpdateFrameData(){
    if(clip == nullptr || textureWidth < 2 || clip->GetDuration() <= 0.0f){
        currentFrame = nextFrame = 0;
        frameBlend = 0.0f;
        return;
    }

    const float start = clip->GetStartTime();
    const float duration = clip->GetDuration();
    const float normalizedTime = std::clamp((currentTime - start) / duration, 0.0f, 1.0f);
    const float frame = normalizedTime * float(textureWidth - 1);
    currentFrame = static_cast<unsigned int>(frame);
    nextFrame = std::min(currentFrame + 1, textureWidth - 1);
    frameBlend = frame - float(currentFrame);
}

Vector4 GpuAnimator::GetPerInstanceData() const{
    return Vector4(float(currentFrame), float(nextFrame), frameBlend, 0.0f);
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
