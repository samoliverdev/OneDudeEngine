#include "OD/pch.h"
#include "GpuAnimatorSample.h"
#include "Ultis/CameraMovement.h"
#include "Ultis/Ultis.h"
#define TestAnimatorHybrid
#ifdef TestAnimatorHybrid
#include <OD/Animation/AnimatorHybrid.h>
#endif
#include <OD/Animation/GpuAnimationBaker.h>
#include <OD/Animation/GpuAnimator.h>
#include <OD/Core/Application.h>
#include <OD/Editor/Editor.h>
#include <OD/Graphics/Material.h>
#include <OD/Graphics/Model.h>
#include <OD/Graphics/Shader.h>
#include <OD/Graphics/Texture.h>
#include <OD/RenderPipeline/CameraComponent.h>
#include <OD/RenderPipeline/EnvironmentComponent.h>
#include <OD/RenderPipeline/LightComponent.h>
#include <OD/RenderPipeline/ModelRendererComponent.h>
#include <OD/Scene/SceneManager.h>
#include "OD/Scene/SceneManagerRegistration.h"

void GpuAnimatorSample::OnInit(){
    SceneManager::Get().RegisterScript<CameraMovementScript>("CameraMovementScript");
    Ref<Scene> scene = SceneManager::Get().NewScene();

    Entity environment = scene->AddEntity("Environment");
    scene->AddComponent<EnvironmentComponent>(environment).settings.ambient = Color{0.11f, 0.16f, 0.25f, 1.0f};

    Entity light = scene->AddEntity("Light");
    LightComponent& lightComponent = scene->AddComponent<LightComponent>(light);
    lightComponent.color = {1, 1, 1};
    lightComponent.renderShadow = true;
    scene->GetComponent<TransformComponent>(light).Position(Vector3(-2, 4, -1));
    scene->GetComponent<TransformComponent>(light).LocalEulerAngles(Vector3(45, -125, 0));

    Entity camera = scene->AddEntity("Camera");
    CameraComponent& cameraComponent = scene->AddComponent<CameraComponent>(camera);
    cameraComponent.renderingPath = RenderingPath::Forward;
    cameraComponent.farClipPlane = 1000;
    scene->GetComponent<TransformComponent>(camera).LocalPosition(Vector3(0, 15, 15));
    scene->GetComponent<TransformComponent>(camera).LocalEulerAngles(Vector3(-25, 0, 0));
    scene->AddComponent<ScriptComponent>(camera).AddScript<CameraMovementScript>()->moveSpeed = 60;

    model = ResourceManager::Get().LoadByPath<Model>("Sandbox/Animations/RumbaDancing3.glb");
    if(!model || model->animationClips.empty() || model->meshs.empty() || model->materials.empty()){
        LogError("GpuAnimatorSample requires Sandbox/Animations/RumbaDancing3.glb with a mesh and animation clip");
        return;
    }
    if(model->skeleton.GetBindPose().Size() > 120){
        LogError("GpuAnimatorSample supports up to 120 joints");
        return;
    }

    Clip* clip = model->animationClips[0].get();
    animationTexture = GpuAnimationBaker::Bake(model->skeleton, *clip);
    Ref<Texture2D> skinMatrixTexture = GpuAnimationBaker::BakeSkinMatrices(model->skeleton, *clip);
    Ref<Shader> shader = ResourceManager::Get().LoadByPath<Shader>("Engine/Shaders/LitGpuAnim.glsl");
    if(!animationTexture || !skinMatrixTexture || !shader){
        LogError("GpuAnimatorSample could not create its animation texture or shader");
        return;
    }

    if(!model->materials.front()){
        LogError("GpuAnimatorSample requires a first model material to create the GPU animation override");
        return;
    }
    Ref<Material> animationMaterial = ResourceManager::Get().Create<Material>(*model->materials.front());
    animationMaterial->SetShader(shader);
    animationMaterial->SetTexture("animTex", animationTexture);
    animationMaterial->SetTexture("skinMatrixTex", skinMatrixTexture);
    animationMaterial->SetMatrix4("invBindPose", model->skeleton.GetInvBindPose().data(),
        static_cast<int>(model->skeleton.GetInvBindPose().size()));
    animationMaterial->SetEnableInstancing(true);

#ifdef TestAnimatorHybrid
    animationMaterial->EnableKeyword("HybridBakedMatrices");
    auto hybridClip = CreateRef<AnimatorHybridClip>(model->animationClips.front());
#endif

    Ref<Model> floorModel = ResourceManager::Get().LoadByPath<Model>("Sandbox/Models/plane.glb");
    if(floorModel){
        Entity floor = scene->AddEntity("Floor");
        scene->GetComponent<TransformComponent>(floor).LocalScale(Vector3(55.0f));
        ModelRendererComponent& floorRenderer = scene->AddComponent<ModelRendererComponent>(floor);
        floorRenderer.SetModel(floorModel);
        floorRenderer.GetMaterialsOverride()[0] = LoadFloorMaterial();
    }

    constexpr int size = 32 * 1.5f;
    int characterCount = 0;
    for(int x = -(size / 2); x <= size / 2; ++x){
        for(int z = -(size / 2); z <= size / 2; ++z){
            Entity actor = scene->AddEntity("GpuAnimatedActor_" + std::to_string(x) + "_" + std::to_string(z));
            TransformComponent& transform = scene->GetComponent<TransformComponent>(actor);
            transform.Position(Vector3(float(x) * 2.0f, 0.0f, float(z) * 2.0f));

            ModelRendererComponent& renderer = scene->AddComponent<ModelRendererComponent>(actor);
            renderer.SetModel(model);
            renderer.useCustomData = true;
            for(Ref<Material>& materialOverride: renderer.GetMaterialsOverride()){
                materialOverride = animationMaterial;
            }

#ifdef TestAnimatorHybrid
            auto& cpuRenderer = scene->AddComponent<SkinnedModelRendererComponent>(actor);
            cpuRenderer.SetModel(model);
            cpuRenderer.draw = false;
            cpuRenderer.useSkinnedData = true;
            for(Ref<Material>& materialOverride: cpuRenderer.GetMaterialsOverride()){
                materialOverride = animationMaterial;
            }

            auto& animator = scene->AddComponent<AnimatorHybrid>(actor);
            animator.Play(hybridClip);
#else
            GpuAnimator& animator = scene->AddComponent<GpuAnimator>(actor);
            animator.Play(clip, GpuAnimationBaker::DefaultTextureWidth);
#endif
            const float phase = float(rand()) / float(RAND_MAX);
            animator.SetTime(clip->GetStartTime() + phase * clip->GetDuration());
            ++characterCount;
        }
    }
    LogInfo("GPU animated characters: %d", characterCount);

    //scene->Start();
    Application::AddModule<Editor>(true);
}

void GpuAnimatorSample::OnUpdate(float){}
void GpuAnimatorSample::OnRender(float){}

void GpuAnimatorSample::OnGUI(){
    ImGui::Begin("GPU Animator Prototype");
#ifdef TestAnimatorHybrid
    if(auto scene = SceneManager::Get().GetActiveScene()){
        auto animators = scene->GetRegistry().view<AnimatorHybrid>();
        if(animators.begin() != animators.end()){
            const bool gpu = animators.get<AnimatorHybrid>(*animators.begin()).GetBackend() == AnimatorHybrid::Backend::GPU;
            const bool selectCpu = ImGui::RadioButton("CPU", !gpu);
            ImGui::SameLine();
            const bool selectGpu = ImGui::RadioButton("GPU", gpu);
            if(selectCpu || selectGpu){
                const auto backend = selectGpu ? AnimatorHybrid::Backend::GPU : AnimatorHybrid::Backend::CPU;
                for(auto [entity, animator]: animators.each()){
                    animator.SetBackend(backend);
                }
            }
        }
    }
#else
    ImGui::Text("Chapter 15 animation texture crowd");
    ImGui::Text("Scene entities use ModelRendererComponent + GpuAnimator");
    ImGui::Text("Instance data: source frame, target frame, crossfade weight");
#endif
    ImGui::End();
}

void GpuAnimatorSample::OnResize(int, int){}
void GpuAnimatorSample::OnExit(){}
