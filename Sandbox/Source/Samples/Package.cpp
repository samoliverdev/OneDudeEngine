#include "OD/pch.h"
#include "Package.h"
#include "Ultis/CameraMovement.h"
#include "Ultis/Ultis.h"
#include <OD/Core/Application.h>
#include <OD/Core/TarPackage.h>
#include <OD/Core/MinizPackage.h>
#include <OD/Core/PhysFSPackage.h>
#include <OD/Scene/SceneManager.h>
#include "OD/Scene/SceneManagerRegistration.h"
#include <OD/RenderPipeline/EnvironmentComponent.h>
#include <OD/RenderPipeline/CameraComponent.h>
#include <OD/RenderPipeline/LightComponent.h>
#include <OD/RenderPipeline/MeshRendererComponent.h>
#include <OD/Graphics/Model.h>
#include <OD/Graphics/Cubemap.h>
#include <OD/Graphics/Material.h>
#include <OD/Editor/Editor.h>

void PackageSample::OnInit(){
    LogInfo("Game Init");
    Application::Vsync(false);

    auto& SceneManager = SceneManager::Get();
    SceneManager.RegisterScript<CameraMovementScript>("CameraMovementScript");
    OD::Ref<OD::Scene> scene = SceneManager.NewScene();

    //scene->RemoveSystem<StandRenderPipeline>();
    //scene->AddSystem<DeferredRenderPipeline>();

    Entity camera = scene->AddEntity("Camera");
    CameraComponent& cam = scene->AddComponent<CameraComponent>(camera);
    cam.viewportRect = Vector4(0, 0, 0.5f, 0.5f);
    cam.renderingPath = RenderingPath::Deferred;
    scene->GetComponent<TransformComponent>(camera).LocalPosition(Vector3(7, 2.5, 0));
    scene->GetComponent<TransformComponent>(camera).LocalEulerAngles(Vector3(-8, 90, 0));
    scene->AddComponent<ScriptComponent>(camera).AddScript<CameraMovementScript>()->moveSpeed = 10;
    //camMove.transform = &camera->GetComponent<TransformComponent>()();
    //camMove.moveSpeed = 60;
    cam.farClipPlane = 1000;

    Entity light = scene->AddEntity("Directional Light");
    LightComponent& lightComponent = scene->AddComponent<LightComponent>(light);
    lightComponent.color = {1,1,1};
    lightComponent.intensity = 1.5f;
    lightComponent.renderShadow = true;
    scene->GetComponent<TransformComponent>(light).Position(Vector3(-2, 4, -1));
    scene->GetComponent<TransformComponent>(light).LocalEulerAngles(Vector3(95, 95, -30));

    //Ref<Package> package = CreateRef<TarPackage>("Sandbox/PackageTest.tar");
    //Ref<Package> package = CreateRef<MinizPackage>("Sandbox/PackageTest.zip");

    //PhysFS::Init();
    if(!PhysFS::Mount("Sandbox/PackageTest.zip")) return;
    ResourceManager::Get().Mount(PhysFS::GetPackage());
    
    //Ref<Texture2D> tex = Texture2D::CreateFromPackage("image.png", *PhysFS::GetPackage(), {});
    //Ref<Model> model = Model::CreateFromPackage("Cube.glb", *PhysFS::GetPackage(), {});
    Ref<Texture2D> tex = ResourceManager::Get().LoadByPath<Texture2D>("image.png");
    Ref<Model> model = ResourceManager::Get().LoadByPath<Model>("Cube.glb");

    //PhysFSPackage::Unmount("Sandbox/PackageTest.zip");
    //AssetManager::Get().UnMount(PhysFS::GetPackage());
    //PhysFS::Shutdown();

    Assert(model->meshs.size() > 0);
    
    Entity meshEntity = scene->AddEntity("Mesh");
    MeshRendererComponent& meshRenderer = scene->AddComponent<MeshRendererComponent>(meshEntity);
    meshRenderer.mesh = model->meshs[0];
    meshRenderer.material = ResourceManager::Get().Create<Material>(ResourceManager::Get().LoadByPath<Shader>("Engine/Shaders/Lit2.glsl"));
    meshRenderer.material->SetTexture("mainTex", tex);

    Application::AddModule<Editor>();
    //scene->Start();
}

void PackageSample::OnUpdate(float deltaTime){

}

void PackageSample::OnRender(float deltaTime){

}

void PackageSample::OnGUI(){

}

void PackageSample::OnResize(int width, int height){

}

void PackageSample::OnExit(){

}
