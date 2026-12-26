#include "OD/pch.h"
#include "AnimatorHybrid.h"
#include "OD/RenderPipeline/ModelRendererComponent.h"
#include "OD/Core/Application.h"
#include "OD/Scene/SceneManager.h"
#include "OD/Scene/SceneManagerRegistration.h"
#include <taskflow/taskflow.hpp>

namespace OD{

AnimatorHybridClip::AnimatorHybridClip(Ref<Clip> clip, unsigned int atlasSlot)
    : slot(atlasSlot), source(clip), clamped(clip ? *clip : Clip{}){
    clamped.SetLooping(false);
}

void AnimatorHybrid::Play(Ref<AnimatorHybridClip> data, unsigned int textureWidth){
    outgoing = nullptr;
    clip = data;
    playback.Play(clip ? clip->source.get() : nullptr, textureWidth, clip ? clip->slot : 0);
}

void AnimatorHybrid::CrossFade(Ref<AnimatorHybridClip> target, float seconds){
    if(!target || !target->source) return;
    if(!clip || seconds <= 0.0f){
        Play(target, playback.textureWidth >= 2 ? playback.textureWidth : GpuAnimationBaker::DefaultTextureWidth);
        return;
    }
    if(target->source == clip->source && target->slot == clip->slot) return;
    playback.CrossFade(target->source.get(), seconds, target->slot);
    outgoing = playback.outgoing ? clip : nullptr;
    clip = target;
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
                animator.clip = CreateRef<AnimatorHybridClip>(clip, playback.slot);
                playback.BindClip(clip.get());
            }
        }
        if(!playback.GetClip() || !animator.clip || playback.textureWidth < 2) continue;
        if(playing) playback.Update(deltaTime);

        if(!playback.outgoing) animator.outgoing.reset();
        const bool gpuActive = animator.backend == AnimatorHybrid::Backend::GPU;
        gpu.draw = gpuActive;
        cpu.draw = !gpuActive;
        const Vector4 frames = playback.GetPerInstanceData();
        if(gpuActive){
            gpu.customData = frames;
            gpu.useCustomData = true;
            continue;
        }

        // Convert atlas columns back to local frames, including the loop seam.
        const auto width = playback.textureWidth;
        const float time = GpuAnimationBaker::GetBakedFrameTime(
            *playback.GetClip(), static_cast<unsigned int>(frames.y) % width, width);
        const float sourceTime = animator.outgoing ? GpuAnimationBaker::GetBakedFrameTime(
            *animator.outgoing->source, static_cast<unsigned int>(frames.x) % width, width) : 0.0f;
        auto evaluatePose = [renderer = &cpu, model, clip = animator.clip, time,
                             source = animator.outgoing, sourceTime, weight = frames.z](){
            const auto& inverseBind = model->skeleton.GetInvBindPose();
            renderer->finalPose = model->skeleton.GetBindPose();
            clip->clamped.Sample(renderer->finalPose, time);
            auto& palette = renderer->posePalette;
            renderer->finalPose.GetMatrixPalette(palette, inverseBind);
            if(source){
                Pose pose = model->skeleton.GetBindPose();
                source->clamped.Sample(pose, sourceTime);
                AlignedVector<Matrix4> from;
                pose.GetMatrixPalette(from, inverseBind);
                for(size_t i = 0; i < palette.size(); ++i){
                    palette[i] = from[i] + (palette[i] - from[i]) * weight;
                }
            }
        };
        cpu.postUpdatePosePalette = false;
        cpu.skipSkinnedDataUpdate = false;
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
