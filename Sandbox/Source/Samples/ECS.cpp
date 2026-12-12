#include "OD/pch.h"
#include "ECS.h"
//#include <OD/AnimationSystem/Animator.h>
#include "Ultis/CameraMovement.h"
#include "Ultis/Ultis.h"
#include <OD/Scene/SceneManager.h>
#include "OD/Scene/SceneManagerRegistration.h"
#include <OD/Graphics/Shader.h>
#include <OD/Graphics/Model.h>
#include <OD/Graphics/Texture.h>
#include <OD/Graphics/Material.h>
#include <OD/RenderPipeline/ModelRendererComponent.h>
#include <OD/RenderPipeline/LightComponent.h>
#include <OD/RenderPipeline/EnvironmentComponent.h>
#include <OD/RenderPipeline/CameraComponent.h>
#include <OD/Audio/AudioSystem.h>
#include <OD/Core/Application.h>
#include <OD/Editor/Editor.h>
/*#include <soloud.h>
#include <soloud_wav.h>
#include <soloud_speech.h>
#include <soloud_thread.h>*/
#include <future>
#include <assert.h>
//#include <OD/RenderPipeline/StandRenderPipeline.h>

void ECSSample::AddTransparent(Vector3 pos){
    Assert(SceneManager::Get().GetActiveScene() != nullptr);
    Scene& scene = *SceneManager::Get().GetActiveScene();

    Entity et = scene.AddEntity("Transparent");
    scene.GetComponent<TransformComponent>(et).Position(pos);
    scene.GetComponent<TransformComponent>(et).LocalScale(Vector3(10, 10, 10));
    ModelRendererComponent& _meshRenderer3 = scene.AddComponent<ModelRendererComponent>(et);
    _meshRenderer3.SetModel(ResourceManager::Get().LoadByPath<Model>("Engine/Models/plane.obj"));

    for(auto i: _meshRenderer3.GetModel()->materials){
        i->SetShader(ResourceManager::Get().LoadByPath<Shader>("Engine/Shaders/UnlitBlend.glsl"));
        i->SetTexture("mainTex", ResourceManager::Get().LoadByPath<Texture2D>("Sandbox/Textures/blending_transparent.png"));
        //i->SetTexture("mainTex", AssetManager::Get().LoadAsset<Texture2D>("res/Engine/Textures/blending_transparent.png"));
    }
}

void ECSSample::OnInit(){
    LogInfo("Game Init");
    //soloud.init();

    //Ref<Shader> _shaderTest = Shader::CreateFromFile("res/Engine/Shaders/_BaseShaderTest.glsl");

    //LogInfo("Size of: %zd", sizeof(ArchiveNode));

    /*sample.load("res/Game/Sounds/2ne1_2.mp3");
    soloud.play(sample);*/

    Application::Vsync(false);

    //SceneManager::Get().RegisterSystem<PhysicsSystem>("PhysicsSystem");
    //SceneManager::Get().RegisterSystem<StandRendererSystem>("StandRendererSystem");
    //SceneManager::Get().RegisterSystem<ScriptSystem>("ScriptSystem");
    SceneManager::Get().RegisterScript<CameraMovementScript>("CameraMovementScript");
    SceneManager::Get().RegisterScript<RotateScript>("RotateScript");

    OD::Scene& scene = *SceneManager::Get().NewScene();
    //scene->RemoveSystem<StandRenderPipeline>();
    //scene->AddSystem<StandRenderPipeline2>();

    //scene->GetSystem<StandRendererSystem>()->sceneLightSettings.ambient = Vector3(0.11f,0.16f,0.25f) * 1.0f;
    //scene->Start();

    Ref<Model> floorModel = ResourceManager::Get().LoadByPath<Model>("Sandbox/Models/plane.obj");
    floorModel->SetShader(ResourceManager::Get().LoadByPath<Shader>("Engine/Shaders/Lit.glsl"));

    //floorModel->materials[0]->shader = AssetManager::Get().LoadShaderFromFile("res/Builtins/Shaders/StandDiffuse.glsl");
    //floorModel->materials[0]->SetTexture("mainTex", AssetManager::Get().LoadTexture2D("res/textures/floor.jpg", OD::TextureFilter::Linear, false));
    //floorModel->materials[0]->SetVector4("color", Vector4(1, 1, 1, 1));

    Ref<Model> cubeModel = ResourceManager::Get().LoadByPath<Model>("Sandbox/Models/Cube.obj");
    cubeModel->SetShader(ResourceManager::Get().LoadByPath<Shader>("Engine/Shaders/Lit.glsl"));
    //cubeModel->materials[0]->shader = AssetManager::Get().LoadShaderFromFile("res/Builtins/Shaders/StandDiffuse.glsl");
    //cubeModel->materials[0]->SetTexture("mainTex", AssetManager::Get().LoadTexture2D("res/textures/floor.jpg", OD::TextureFilter::Linear, false));
    //cubeModel->materials[0]->SetVector4("color", Vector4(1, 1, 1, 1));

    Entity env = scene.AddEntity("Env");
    scene.AddComponent<EnvironmentComponent>(env).settings.ambient = Color{0.11f, 0.16f, 0.25f, 1};

    Entity e = scene.AddEntity("Floor");
    scene.GetComponent<TransformComponent>(e).Position(Vector3(0,-2, 0));
    scene.GetComponent<TransformComponent>(e).LocalScale(Vector3(10, 1, 10));
    ModelRendererComponent& _meshRenderer = scene.AddComponent<ModelRendererComponent>(e);
    Assert(floorModel != nullptr); 
    _meshRenderer.SetModel(floorModel);
    Assert(_meshRenderer.GetMaterialsOverride().size() > 0);
    _meshRenderer.GetMaterialsOverride()[0] = LoadFloorMaterial();

    Entity e2 = scene.AddEntity("Cube");
    scene.GetComponent<TransformComponent>(e2).Position(Vector3(-8, 0, -4));
    scene.GetComponent<TransformComponent>(e2).LocalScale(Vector3(4*1, 4*1, 4*1));
    ModelRendererComponent& _meshRenderer2 = scene.AddComponent<ModelRendererComponent>(e2);
    Assert(cubeModel != nullptr); 
    _meshRenderer2.SetModel(cubeModel);
    Assert(_meshRenderer2.GetMaterialsOverride().size() > 0);
    _meshRenderer2.GetMaterialsOverride()[0] = LoadFloorMaterial();

    /*Entity sponza = scene->AddEntity("Sponza");
    sponza.GetComponent<TransformComponent>().position(Vector3(0,0,0));
    sponza.GetComponent<TransformComponent>().localScale(Vector3(1, 1, 1));
    MeshRendererComponent& sponzaModel = sponza.AddComponent<MeshRendererComponent>();
    sponzaModel.model(AssetManager::Get().LoadModel(
        "res/Sponza/sponza.obj",
        AssetManager::Get().LoadShaderFromFile("res/Builtins/Shaders/StandDiffuse.glsl")
    ));*/

    AddTransparent(Vector3(5, 3, -8));
    AddTransparent(Vector3(6, 3, -12));
    AddTransparent(Vector3(8, 3, -20));

    Entity camera = scene.AddEntity("Camera");
    CameraComponent& cam = scene.AddComponent<CameraComponent>(camera);
    scene.GetComponent<TransformComponent>(camera).LocalPosition(Vector3(0, 2, 4));
    scene.GetComponent<TransformComponent>(camera).LocalEulerAngles(Vector3(-25, 0, 0));
    scene.AddComponent<ScriptComponent>(camera).AddScript<CameraMovementScript>()->moveSpeed = 60;
    //camMove.transform = &camera->GetComponent<TransformComponent>()();
    //camMove.moveSpeed = 60;
    cam.farClipPlane = 1000;

    mainEntity = scene.AddEntity("Main");
    scene.GetComponent<TransformComponent>(mainEntity).LocalPosition(Vector3(2, 0, 0));
    /*MeshRendererComponent& meshRenderer = mainEntity.AddComponent<MeshRendererComponent>();
    meshRenderer.model(AssetManager::Get().LoadModel(
        "res/models/backpack/backpack.obj",
        AssetManager::Get().LoadShaderFromFile("res/Builtins/Shaders/StandDiffuse.glsl")
    ));
    meshRenderer.subMeshIndex(-1);*/
    scene.AddComponent<ScriptComponent>(mainEntity).AddScript<RotateScript>();

    light = scene.AddEntity("Directional Light");
    LightComponent& lightComponent = scene.AddComponent<LightComponent>(light);
    lightComponent.color = {1,1,1};
    lightComponent.intensity = 1;
    lightComponent.renderShadow = false;
    scene.GetComponent<TransformComponent>(light).Position(Vector3(-2, 4, -1));
    scene.GetComponent<TransformComponent>(light).LocalEulerAngles(Vector3(45, -125, 0));
    
    ///*
    Entity pointLight = scene.AddEntity("Point Light");
    LightComponent& _pointLight = scene.AddComponent<LightComponent>(pointLight);
    _pointLight.type = LightComponent::Type::Point;
    _pointLight.color = {1,1,1};
    _pointLight.intensity = 5;
    _pointLight.radius = 10;
    scene.GetComponent<TransformComponent>(pointLight).Position(Vector3(4, 4, 0));

    Entity pointLight2 = scene.AddEntity("Point Light 2");
    LightComponent& _pointLight2 = scene.AddComponent<LightComponent>(pointLight2);
    _pointLight2.type = LightComponent::Type::Point;
    _pointLight2.color = {0,0,1};
    _pointLight2.intensity = 5;
    _pointLight2.radius = 20;
    scene.GetComponent<TransformComponent>(pointLight2).Position(Vector3(-3, 0.5f, 0));
    //*/

    auto mat = LoadFloorMaterial();
    mat->SetEnableInstancing(true);

    for(int i = 0; i < 10000; i++){
        float posRange = 200;

        Entity e = scene.AddEntity("Entity" + std::to_string(random(0, 200)));
        scene.AddComponent<ScriptComponent>(e).AddScript<RotateScript>();
        ModelRendererComponent& mr = scene.AddComponent<ModelRendererComponent>(e);
        mr.SetModel(cubeModel);
        mr.GetMaterialsOverride()[0] = mat;
    
        float angle = 20.0f * i; 
        scene.GetComponent<TransformComponent>(e).LocalPosition(Vector3(random(-posRange, posRange), random(0, posRange), random(-posRange, posRange)));
        scene.GetComponent<TransformComponent>(e).LocalEulerAngles(Vector3(random(-180, 180), random(-180, 180), random(-180, 180)));
        otherEntity = e;

        scene.SetParent(mainEntity, e);
    }

    Entity audioSourceEntity = scene.AddEntity("AudioSource");
    AudioSourceComponent& audioSource = scene.AddComponent<AudioSourceComponent>(audioSourceEntity);
    /*audioSource.clip = AssetManager::Get().LoadAsset<AudioClip>("res/Game/Sounds/2ne1_2.mp3");
    audioSource.Play();*/

    Application::AddModule<Editor>();
    //scene.Start();
}

void ECSSample::OnUpdate(float deltaTime){
    //camMove.OnUpdate();

    //mainEntity.GetComponent<TransformComponent>().localEulerAngles(Vector3(0, Platform::GetTime() * 40, 0));
    //otherEntity.GetComponent<TransformComponent>().position(Vector3(-5, 2, -1.5f));

    //SceneManager::Get().GetActiveScene()->Update();

    /*if(Input::IsKeyDown(KeyCode::A)){
        LogInfo("OnKeyDown A");
    }

    if(Input::IsKeyUp(KeyCode::A)){
        LogInfo("OnKeyUp A");
    }

    if(Input::IsMouseButtonDown(MouseButton::Left)){
        LogInfo("OMouseButtonDown Left");
    }*/
}   

void ECSSample::OnRender(float deltaTime){
    //Renderer::SetDepthTest(DepthTest::LESS);
    //Renderer::SetCullFace(CullFace::BACK);

    //SceneManager::Get().GetActiveScene()->Draw();

    /*Vector3 pos = otherEntity.GetComponent<TransformComponent>().position();

    gismoTransform.localRotation(otherEntity.GetComponent<TransformComponent>().rotation());

    gismoTransform.localPosition(pos);
    gismoTransform.localScale(Vector3(1.1f, 1.1f, 1.1f));
    Renderer::DrawWireCube(gismoTransform.GetLocalModelMatrix(), Vector3(0,0,1), 1);

    
    gismoTransform.localPosition(light.GetComponent<TransformComponent>().position());
    gismoTransform.localScale(Vector3(0.2f, 0.2f, 0.2f));
    Renderer::DrawWireCube(gismoTransform.GetLocalModelMatrix(), Vector3(0,0,1), 1);
    Renderer::DrawLine(
        light.GetComponent<TransformComponent>().position(), 
        light.GetComponent<TransformComponent>().position() + light.GetComponent<TransformComponent>().forward(),
        Vector3(1,0,1), 
        2
    );*/
}

void ECSSample::OnGUI(){
    /*
    ImGui::Begin("Directional Light");

    static float translation[] = {45, -125, 0.0};
    ImGui::SliderFloat3("light rotation", translation, -180, 180);
    light.GetComponent<TransformComponent>().localEulerAngles(Vector3(translation[0], translation[1], translation[2]));

    static float color[4] = { 1.0f,1.0f,1.0f,1.0f };
    ImGui::ColorEdit3("color", color);
    light.GetComponent<LightComponent>().color = Vector3(color[0], color[1], color[2]);
    
    ImGui::End();
    */
}

void ECSSample::OnResize(int width, int height){}
void ECSSample::OnExit(){}