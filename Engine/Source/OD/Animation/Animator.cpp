#include "OD/pch.h"
#include "Animator.h"
#include "OD/Core/Application.h"
#include "OD/Core/Instrumentor.h"
#include "OD/Graphics/Model.h"
#include "OD/RenderPipeline/MeshRendererComponent.h"
#include "OD/RenderPipeline/ModelRendererComponent.h"
#include "OD/RenderPipeline/StandRenderPipeline.h"
#include "OD/RenderPipeline/CameraComponent.h"
#include "OD/Scene/SceneManager.h"
#include "OD/Scene/SceneManagerRegistration.h"
#include <taskflow/taskflow.hpp> 
#include <taskflow/algorithm/for_each.hpp>
#include <execution>

namespace OD{

void AnimatorModuleInit(){
    SceneManager::Get().RegisterCoreComponent<AnimatorComponent>("AnimatorComponent", "Animation");
    SceneManager::Get().RegisterSystem<AnimatorSystem>("AnimatorSystem");
}

void AnimatorComponent::OnGui(Entity& e, Scene& scene){
    AnimatorComponent& anim = scene.GetComponent<AnimatorComponent>(e);

    int i = 0;
    for(auto& layer: anim.layers){
        std::string curAnim = layer.controller.GetCurrentClip() != nullptr ? layer.controller.GetCurrentClip()->GetName() : "None";
        ImGui::Text("Layer: %d, CurrentClip: %s, Time: %f", i, curAnim.c_str(), layer.controller.GetCurrentTime());
        i += 1;
    }

    ImGui::Checkbox("Enable", &anim.enable);
    auto& lod = anim.animationLod;
    ImGui::Checkbox("Animation LOD", &lod.enabled);
    if(lod.enabled){
        ImGui::TextUnformatted("LOD 0   Every frame");
        ImGui::DragInt("LOD 1 start distance", &lod.mediumDistance, 0.25f, 1, 1000000);
        ImGui::DragInt("LOD 1 pose FPS", &lod.mediumFps, 1, 1, 240);
        ImGui::DragInt("LOD 2 start distance", &lod.farDistance, 0.25f, lod.mediumDistance + 1, 1000001);
        ImGui::DragInt("LOD 2 pose FPS", &lod.farFps, 1, 1, lod.mediumFps);
        lod.mediumDistance = std::clamp(lod.mediumDistance, 1, 1000000);
        lod.farDistance = std::max(lod.mediumDistance + 1, lod.farDistance);
        lod.mediumFps = std::clamp(lod.mediumFps, 1, 240);
        lod.farFps = std::clamp(lod.farFps, 1, lod.mediumFps);
    }

    ImGui::InputInt("ToPlay", &anim.toPlay);

    ImGui::DrawString("_ToPlay", anim._toPlay);

    ImGui::Checkbox("testRootMotion", &anim.testRootMotion);
}

int AnimatorComponent::AnimationLod::UpdateRate(float distanceSquared) const{
    if(!enabled) return 0;
    float medium = float(std::max(1, mediumDistance));
    float far = std::max(float(farDistance), medium + 1.f);
    if(distanceSquared < medium * medium) return 0;
    int midRate = std::clamp(mediumFps, 1, 240);
    return distanceSquared < far * far ? midRate : std::clamp(farFps, 1, midRate);
}

bool AnimatorComponent::SchedulePose(int rate, float dt){
    holdingPose = false;
    if(rate == 0 || rate != previousRate){
        samplePhase = 0;
        previousRate = rate;
        return true;
    }
    samplePhase += dt * rate;
    if(samplePhase >= 1.f){
        samplePhase = std::fmod(samplePhase, 1.f);
        return true;
    }
    holdingPose = true;
    return false;
}

void AnimatorComponent::Play(ClipT* clip, int layer){
    if(layer < 0 && layer >= layers.size()){
        LogWarning("Try Play Invalid Layer: %d", layer);
        return;
    }

    layers[layer].controller.Play(clip);

    //controller.Play(clip);
}

void AnimatorComponent::FadeTo(ClipT* target, float fadeTime, int layer){
    if(layer < 0 && layer >= layers.size()){
        LogWarning("Try FadeTo Invalid Layer: %d", layer);
        return;
    }

    if(layers[layer].controller.WasSkeletonSet() == false) return; //Info: Quick fix, maybe change later
    layers[layer].controller.FadeTo(target, fadeTime);

    /*if(controller.WasSkeletonSet() == false) return; //Info: Quick fix, maybe change later
    controller.FadeTo(target, fadeTime);*/
}

void AnimatorComponent::PushLayer(){
    layers.push_back({});
}

void AnimatorComponent::PopLayer(){
    if(layers.size() <= 1){
        LogWarning("Try to pop the main layer");
        return;
    }

    layers.pop_back();
}

AnimatorComponent::Layer& AnimatorComponent::GetLayer(int layer){
    return layers[layer];
}

int AnimatorComponent::LayerCount(){
    return layers.size();
}

AnimatorSystem::AnimatorSystem(){
    name = "AnimatorSystem";
}

int AnimatorSystem::Type(){ 
    return SystemType::Stand | SystemType::Animation; 
}

void AnimatorSystem::Update(Scene& scene){
    auto view = scene.GetRegistry().view<AnimatorComponent, SkinnedModelRendererComponent>();
    for(auto [entity, anim, skinned]: view.each()){
        if(anim.toPlay >= 0 && skinned.GetModel() != nullptr){
            anim.Play(skinned.GetModel()->animationClips[anim.toPlay].get());
            anim.toPlay = -1;
        }

        if(anim._toPlay.empty() == false && skinned.GetModel() != nullptr){
            Ref<ClipT> clip = skinned.GetModel()->FindClipByName(anim._toPlay);
            if(clip != nullptr) anim.Play(clip.get());
            anim._toPlay = "";
        }
    }
}

#include <thread>   // for std::thread::hardware_concurrency

template<typename... Components, typename Func>
void ParallelForEach(Scene* scene, Func&& func){
    auto view = scene->GetRegistry().view<Components...>();
    auto& entities = *view.handle();

    size_t total_entities = entities.size();
    if (total_entities == 0)
        return;

    unsigned int numTasks = std::thread::hardware_concurrency();
    if (numTasks == 0) numTasks = 1;

    size_t entities_per_task = total_entities / numTasks;
    size_t remaining_entities = total_entities % numTasks;

    size_t start_idx = 0;
    for (unsigned int task = 0; task < numTasks; ++task) {
        size_t count = entities_per_task + (task < remaining_entities ? 1 : 0);
        size_t task_start = start_idx; // capture by value

        scene->GetTaskflow().emplace([task_start, task, count, &entities, &view, &func, scene, numTasks, remaining_entities, total_entities, entities_per_task]() {
            for (size_t i = task_start; i < task_start + count && i < entities.size(); ++i) {
                auto entity = entities[i];
                func(entity, view.get<Components>(entity)...);
            }
        });

        start_idx += count;
    }

    scene->RunAllTaskAndSync();
}

template<typename... Components, typename Func>
void ParallelForEach2(Scene* scene, Func&& func) {
    auto view = scene->GetRegistry().group<Components...>();
    auto& entities = view.handle(); // keep reference, cheap and safe

    size_t total_entities = entities.size();
    if (total_entities == 0)
        return;

    unsigned int numThreads = std::thread::hardware_concurrency();
    if (numThreads == 0) numThreads = 1;

    size_t blockSize = total_entities / numThreads;
    size_t remaining = total_entities % numThreads;

    size_t start_idx = 0;

    scene->GetTaskflow().emplace([&entities, total_entities, blockSize, remaining, numThreads, &func, &view](tf::Subflow& subflow) {
        size_t idx = 0;
        for (unsigned int t = 0; t < numThreads; ++t) {
            size_t count = blockSize + (t < remaining ? 1 : 0);
            size_t blockStart = idx;

            // create a task per block
            subflow.emplace([blockStart, count, &entities, &view, &func]() {
                for (size_t i = blockStart; i < blockStart + count && i < entities.size(); ++i) {
                    auto entity = entities[i];
                    func(entity, view.get<Components>(entity)...);
                }
            });

            idx += count;
        }
    });

    //NOTE: i need call this becose the view is destrued on the end of this functions, so maybe in the function use system and sub system to sync the jobs
    scene->RunAllTaskAndSync();
}

void AnimatorSystem::HandlerAnimatorByModel(SkinnedModelRendererComponent& skinned, AnimatorComponent& anim){
    Assert(anim.layers.size() >= 1);

    if(skinned.GetModel() == nullptr) return;
    if(anim.enable == false) return;

    Ref<Model> model = skinned.GetModel();

    for(auto& i: anim.layers){
        if(skinned.posePalette.size() < model->skeleton.GetRestPose().Size()) skinned.posePalette.resize(model->skeleton.GetRestPose().Size());
        if(i.controller.GetCurrentPose().Size() != model->skeleton.GetBindPose().Size()) i.controller.SetSkeleton(model->skeleton); //Info: This Can work better if the model is change

        i.controller.rootMotionIndex = model->rootMotionIndex;
        i.controller.rootMotionPosMask = model->rootMotionPosMask;

        i.controller.Update(Application::DeltaTime());
        //i.controller.GetCurrentPose().GetMatrixPalette(skinned.posePalette, model->skeleton.GetInvBindPose()); 
        //skinned.finalPose = i.controller.GetCurrentPose();
    }

    int i = 0;
    for(auto& layer: anim.layers){
        if(i == 0){
            skinned.finalPose = layer.controller.GetCurrentPose();
        } else {
            if(layer.controller.GetCurrentClip() != nullptr || layer.blendIfClipIsNull){ 
                Blend(layer, skinned.finalPose, layer.controller.GetCurrentPose());
            }
        }
        i += 1;
    }

    skinned.finalPose.GetMatrixPalette(skinned.posePalette, model->skeleton.GetInvBindPose()); 
}

void AnimatorSystem::Blend(AnimatorComponent::Layer& layer, Pose& in, Pose& toBlend){
    Assert(in.Size() == toBlend.Size());

    if(layer.controller.GetSkeleton().GetBindPose().Size() == layer.mask.size()){
        auto& cur = layer.controller.GetCurrentPose();
        for(int i = 0; i < cur.Size(); i++){
            in.SetLocalTransform(i, Transform::Mix(in.GetLocalTransform(i), toBlend.GetLocalTransform(i), layer.mask[i]));
        }
        if(layer.blendMode == AnimatorComponent::LayerBlendMode::SpineProxy){
            // Re-express the clip rotation under the blended parent. Descendants
            // already inherit the correction through their local transforms.
            for(int i = 0; i < in.Size(); i++){
                if(!layer.mask[i]) continue;
                int parent = in.GetParent(i);
                if(parent < 0 || layer.mask[parent]) continue;

                auto local = in.GetLocalTransform(i);
                auto parentRotation = in.GetGlobalTransform(parent).Rotation();
                auto targetRotation = toBlend.GetGlobalTransform(i).Rotation();
                local.Rotation(math::normalize(math::inverse(parentRotation) * targetRotation));
                in.SetLocalTransform(i, local);
            }
        }
    } else {
        auto& cur = layer.controller.GetCurrentPose();
        for(int i = 0; i < cur.Size(); i++){
            in.SetLocalTransform(i, toBlend.GetLocalTransform(i));
        }
    }
}

void AnimatorSystem::HandlerAnimatorByMesh(SkinnedMeshRendererComponent& skinned, AnimatorComponent& anim){
    Assert(anim.layers.size() >= 1);

    if(skinned.mesh == nullptr) return;
    if(skinned.skeleton.GetBindPose().Size() <= 0) return;
    if(anim.enable == false) return;

    for(auto& i: anim.layers){
        if(skinned.posePalette.size() < skinned.skeleton.GetRestPose().Size()) skinned.posePalette.resize(skinned.skeleton.GetRestPose().Size());
        if(i.controller.GetCurrentPose().Size() != skinned.skeleton.GetBindPose().Size()) i.controller.SetSkeleton(skinned.skeleton); //Info: This Can work better if the model is change

        //FIXME: this probabily is not work well, make like HandlerAnimatorByModel
        i.controller.Update(Application::DeltaTime());
        i.controller.GetCurrentPose().GetMatrixPalette(skinned.posePalette, skinned.skeleton.GetInvBindPose()); 
        skinned.finalPose = i.controller.GetCurrentPose();
    }
};


void AnimatorSystem::AnimationUpdate(Scene& scene){
    #ifdef __EMSCRIPTEN__
    return;
    #endif
    OD_PROFILE_SCOPE("AnimatorSystem::Update");

    auto& registry = scene.GetRegistry();
    std::vector<Vector3> cameras;
    bool gatheredCameras = false;
    const float dt = Application::DeltaTime();

    auto gatherCameras = [&](){
        gatheredCameras = true;
        auto* pipeline = scene.GetSystemDynamic<StandRenderPipeline>();
        if(pipeline && pipeline->GetOverrideCamera()){
            cameras.push_back(pipeline->GetOverrideCamera()->viewPos);
            return;
        }
        auto view = registry.view<CameraComponent, TransformComponent, InfoComponent>(entt::exclude<SelfDisable>);
        for(auto [entity, camera, transform, info]: view.each()){
            if(info.enable) cameras.push_back(transform.Position());
        }
    };

    auto shouldSample = [&](Entity entity, AnimatorComponent& anim, Skeleton& skeleton){
        int rate = 0;
        if(anim.animationLod.enabled){
            if(!gatheredCameras) gatherCameras();
            auto* transform = registry.try_get<TransformComponent>(entity);
            if(transform && !cameras.empty()){
                Vector3 position = transform->Position();
                float nearest = std::numeric_limits<float>::max();
                for(const auto& camera: cameras) nearest = std::min(nearest, math::distance2(position, camera));
                rate = anim.animationLod.UpdateRate(nearest);
            }
        }
        anim.heldTime = anim.pendingTime;
        anim.pendingTime = 0;
        if(anim.SchedulePose(rate, dt)) return true;
        for(auto& layer: anim.layers){
            if(layer.controller.GetCurrentPose().Size() != skeleton.GetBindPose().Size() || layer.controller.FinishesClip(dt)){
                anim.holdingPose = false;
                return true;
            }
        }
        // Keep clip clocks, fades and gameplay root motion current between visual samples.
        anim.pendingTime = anim.heldTime + dt;
        for(auto& layer: anim.layers) layer.controller.Update(dt, false);
        return false;
    };

    auto models = registry.group<AnimatorComponent, SkinnedModelRendererComponent>();
    for(auto [entity, anim, skinned]: models.each()){
        auto model = skinned.GetModel();
        if(!anim.enable || !model){
            skinned.skipSkinnedDataUpdate = false;
            anim.previousRate = -1;
            anim.pendingTime = 0;
            anim.holdingPose = false;
            continue;
        }
        skinned.skipSkinnedDataUpdate = !shouldSample(entity, anim, model->skeleton);
        if(skinned.skipSkinnedDataUpdate) continue;
        #if InternalSystemsMulthread
        scene.GetTaskflow().emplace([this, a = &anim, s = &skinned](){ HandlerAnimatorByModel(*s, *a); });
        #else
        HandlerAnimatorByModel(skinned, anim);
        #endif
    }

    auto meshes = registry.view<AnimatorComponent, SkinnedMeshRendererComponent>();
    for(auto [entity, anim, skinned]: meshes.each()){
        if(!anim.enable || !skinned.mesh || !skinned.skeleton.GetBindPose().Size()){
            skinned.skipSkinnedDataUpdate = false;
            anim.previousRate = -1;
            anim.pendingTime = 0;
            anim.holdingPose = false;
            continue;
        }
        skinned.skipSkinnedDataUpdate = !shouldSample(entity, anim, skinned.skeleton);
        if(skinned.skipSkinnedDataUpdate) continue;
        #if InternalSystemsMulthread
        scene.GetTaskflow().emplace([this, a = &anim, s = &skinned](){ HandlerAnimatorByMesh(*s, *a); });
        #else
        HandlerAnimatorByMesh(skinned, anim);
        #endif
    }
}

}
