#include "OD/pch.h"
#include "AnimatorHybrid.h"
#include "OD/Core/Application.h"
#include "OD/Scene/SceneManager.h"
#include "OD/Scene/SceneManagerRegistration.h"
#include <taskflow/taskflow.hpp>

namespace OD{

AnimatorHybridClip::AnimatorHybridClip(Ref<Clip> clip)
    : source(clip), clamped(clip ? *clip : Clip{}){
    clamped.SetLooping(false);
}

void AnimatorHybrid::Play(Ref<AnimatorHybridClip> data, unsigned int textureWidth){
    clip = data;
    playback.Play(clip ? clip->source.get() : nullptr, textureWidth);
}

AnimatorHybridSystem::AnimatorHybridSystem(){
    name = "AnimatorHybridSystem";
}

int AnimatorHybridSystem::Type(){
    return SystemType::Stand | SystemType::Animation;
}

void AnimatorHybridSystem::AnimationUpdate(Scene& scene){
    const bool playing = scene.Running();
    const float deltaTime = Application::DeltaTime();
    auto view = scene.GetRegistry().view<AnimatorHybrid, ModelRendererComponent, SkinnedModelRendererComponent>();
    for(auto [entity, animator, gpu, cpu]: view.each()){
        auto model = cpu.GetModel();
        if(!model || model != gpu.GetModel()) continue;

        auto& playback = animator.playback;
        if(!animator.clip && !playback.clipName.empty()){
            auto clip = model->FindClipByName(playback.clipName);
            if(clip){
                animator.clip = CreateRef<AnimatorHybridClip>(clip);
                playback.BindClip(clip.get());
            }
        }
        if(!playback.GetClip() || !animator.clip || playback.textureWidth < 2) continue;
        if(playing) playback.Update(deltaTime);

        const bool gpuActive = animator.backend == AnimatorHybrid::Backend::GPU;
        gpu.draw = gpuActive;
        cpu.draw = !gpuActive;
        const Vector4 frames = playback.GetPerInstanceData();
        if(gpuActive){
            gpu.customData = frames;
            gpu.useCustomData = true;
            continue;
        }

        // Match the exact frame selected by the GPU matrix path, including the loop seam.
        const auto frame = static_cast<unsigned int>(frames.z < 0.5f ? frames.x : frames.y);
        const float time = GpuAnimationBaker::GetBakedFrameTime(
            *playback.GetClip(), frame, playback.textureWidth);
        auto evaluatePose = [renderer = &cpu, model, clip = animator.clip, time](){
            renderer->finalPose = model->skeleton.GetBindPose();
            clip->clamped.Sample(renderer->finalPose, time);
            renderer->finalPose.GetMatrixPalette(renderer->posePalette, model->skeleton.GetInvBindPose());
            renderer->skipSkinnedDataUpdate = false;
        };
        #if InternalSystemsMulthread
        scene.GetTaskflow().emplace(std::move(evaluatePose));
        #else
        evaluatePose();
        #endif
    }
}

void AnimatorHybridModuleInit(){
    SceneManager::Get().RegisterCoreComponent<AnimatorHybrid>("AnimatorHybrid", "Animation");
    SceneManager::Get().RegisterSystem<AnimatorHybridSystem>("AnimatorHybridSystem");
}

}
