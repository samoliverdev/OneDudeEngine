#include "OD/pch.h"
#include "CharacterController.h"
#include "Ultis/CameraMovement.h"
#include "Ultis/Ultis.h"
#include <OD/Scene/Scripts.h>
#include <OD/Scene/SceneManager.h>
#include "OD/Scene/SceneManagerRegistration.h"
#include <OD/Animation/Animator.h>
#include <OD/Audio/AudioClip.h>
#include <OD/Audio/AudioSystem.h>
#include <OD/Physics/PhysicsSystem.h>
#include <OD/Graphics/Material.h>
#include <OD/Graphics/Shader.h>
#include <OD/Graphics/Model.h>
#include <OD/RenderPipeline/EnvironmentComponent.h>
#include <OD/RenderPipeline/LightComponent.h>
#include <OD/RenderPipeline/CameraComponent.h>
#include <OD/RenderPipeline/ModelRendererComponent.h>
#include <OD/Core/Input.h>
#include <OD/Core/Application.h>
#include <OD/Editor/Editor.h>
#include <assert.h>
//#include <entt/entt.hpp>

struct CameraController: public ScriptBase<CameraController>{
    bool autoHiddenCursor = true;

    float upOffset = 1.4f;
    float distance = 10.0f;
    float sensivity = 5;

    float yMin = -50.0f;
    float yMax = 50.0f;

    float currentX = 0.0f;
    float currentY = 0.0f;

    Entity lookAtTarget;

    double lastMousePosX = 0.0;
    double lastMousePosY = 0.0;

    void OnStart() override{
        if(autoHiddenCursor) Platform::SetCursorState(CursorState::Disabled);
    }

    void OnUpdate() override{
        if(autoHiddenCursor){
            if(Input::IsKeyDown(KeyCode::Escape)) Platform::SetCursorState(CursorState::Normal);
            if(Input::IsMouseButtonDown(MouseButton::Left)) Platform::SetCursorState(CursorState::Disabled);
        }

        TransformComponent& transform = GetScene()->GetComponent<TransformComponent>(GetEntity());

        //Entity target(lookAtTarget, GetEntity().GetScene());
        TransformComponent& lookAt = GetScene()->GetComponent<TransformComponent>(lookAtTarget); //target.GetComponent<TransformComponent>();
        Vector3 lookAtPos = lookAt.Position() + Vector3Up * upOffset;

        double mousePosX;
        double mousePosY;
        Input::GetMousePosition(&mousePosX, &mousePosY);

        float mouseXAxis = -(mousePosX - lastMousePosX);
        float mouseYAxis = -(lastMousePosY - mousePosY);
        mouseXAxis = math::clamp(mouseXAxis, -1.0f, 1.0f);
        mouseYAxis = math::clamp(mouseYAxis, -1.0f, 1.0f);

        lastMousePosX = mousePosX;
        lastMousePosY = mousePosY;

        currentX += mouseXAxis * sensivity;
        currentY += mouseYAxis * sensivity;

        currentY = math::clamp(currentY, yMin, yMax);

        Vector3 Direction = Vector3(0, 0, -distance);
        Quaternion rotation = Quaternion(math::radians(Vector3(currentY, currentX, 0)));
        transform.Position(lookAtPos + rotation * Direction);

        //transform.LookAt(lookAt.Position());
        transform.Rotation(math::quatLookAt(math::normalize(lookAtPos - transform.Position()), Vector3Up));
    }

    template <class Archive>
    void serialize(Archive& ar){
        ArchiveDumpNVP(ar, autoHiddenCursor);
        ArchiveDumpNVP(ar, upOffset);
        ArchiveDumpNVP(ar, distance);
        ArchiveDumpNVP(ar, sensivity);
        ArchiveDumpNVP(ar, yMin);
        ArchiveDumpNVP(ar, yMax);
    }
};

struct PlayerController: public ScriptBase<PlayerController>{
    float moveSpeed = 600;
    float turnSpeed = 20;

    ClipT* idleAnimation;
    ClipT* runningAnimation;

    Ref<AudioClip> shootClip;

    void OnStart() override{
        Assert(idleAnimation != nullptr);
        Assert(runningAnimation != nullptr);

        shootClip = ResourceManager::Get().LoadByPath<AudioClip>("Sandbox/Sounds/633250__aesterial-arts__arcade-shoot.wav");
        AudioSourceComponent& audioSource = GetScene()->AddComponent<AudioSourceComponent>(GetEntity());
        audioSource.clip = shootClip;
    }

    float GetAxisHorizontal(){
        float x = Input::IsKey(KeyCode::D) ? 1 : 0;
        float y = Input::IsKey(KeyCode::A) ? 1 : 0;
        return math::clamp(x - y, -1.0f, 1.0f);
    }

    float GetAxisVertical(){
        float x = Input::IsKey(KeyCode::W) ? 1 : 0;
        float y = Input::IsKey(KeyCode::S) ? 1 : 0;
        return math::clamp(x - y, -1.0f, 1.0f);
    }

    void OnUpdate() override{
        Vector3 moveDir = Vector3Zero;
        RigidbodyComponent& rb = scene->GetComponent<RigidbodyComponent>(entity);
        AnimatorComponent& anim = scene->GetComponent<AnimatorComponent>(entity);

        /*if(Input::IsKey(KeyCode::W)) moveDir += Vector3Back;
        if(Input::IsKey(KeyCode::S)) moveDir += Vector3Forward;
        if(Input::IsKey(KeyCode::A)) moveDir += Vector3Left;
        if(Input::IsKey(KeyCode::D)) moveDir += Vector3Right;
        if(math::length(moveDir) > 1) moveDir = math::normalize(moveDir);*/

        TransformComponent& cam = scene->GetComponent<TransformComponent>(scene->GetMainCamera());
        moveDir = cam.Right() * GetAxisHorizontal() + cam.Back() * GetAxisVertical();
        moveDir.y = 0.0f;
        if(math::length(moveDir) > 1) moveDir = math::normalize(moveDir);

        Assert(Mathf::HasNaN(moveDir) == false);

        rb.Velocity(moveDir * moveSpeed * Application::DeltaTime());
        if(moveDir != Vector3Zero){
            rb.Rotation(
                math::slerp(rb.Rotation(), math::quatLookAt(-moveDir, Vector3Up), turnSpeed * Application::DeltaTime())
            );
        }

        if(moveDir == Vector3Zero){
            if(anim.GetLayer(0).controller.GetCurrentClip() != idleAnimation) anim.FadeTo(idleAnimation, 0.1f);
        } else {
            if(anim.GetLayer(0).controller.GetCurrentClip() != runningAnimation) anim.FadeTo(runningAnimation, 0.1f);
        }

        AudioSourceComponent& audioSource = scene->GetComponent<AudioSourceComponent>(entity);
        if(Input::IsKeyDown(KeyCode::Space)){
            audioSource.Play();
        }
    }

    void OnDestroy() override{}

    template <class Archive>
    void serialize(Archive& ar){
        ArchiveDumpNVP(ar, moveSpeed);
        ArchiveDumpNVP(ar, turnSpeed);
    }
};

void CharacterControllerSample::OnInit(){
    LogInfo("%sGame Init %s", "\033[0;32m", "\033[0m");

    Application::Vsync(true);
    SceneManager::Get().RegisterScript<CameraMovementScript>("CameraMovementScript");
    SceneManager::Get().RegisterScript<CameraController>("CameraController");
    SceneManager::Get().RegisterScript<PlayerController>("PlayerController");

    Ref<Scene> scene = SceneManager::Get().NewScene();

    Entity env = scene->AddEntity("Env");
    scene->AddComponent<EnvironmentComponent>(env).settings.ambient = Color{0.11f, 0.16f, 0.25f, 1};

    Entity light = scene->AddEntity("Light");
    LightComponent& lightComponent = scene->AddComponent<LightComponent>(light);
    lightComponent.color = {1,1,1};
    scene->GetComponent<TransformComponent>(light).Position(Vector3(-2, 4, -1));
    scene->GetComponent<TransformComponent>(light).LocalEulerAngles(Vector3(45, -125, 0));

    Ref<Model> floorModel = ResourceManager::Get().LoadByPath<Model>("Sandbox/Models/plane");
    Ref<Model> cubeModel = ResourceManager::Get().LoadByPath<Model>("Sandbox/Models/Cube");

    Entity floorEntity = scene->AddEntity("Floor");
    ModelRendererComponent& floorRenderer = scene->AddComponent<ModelRendererComponent>(floorEntity);
    floorRenderer.SetModel(floorModel);
    floorRenderer.GetMaterialsOverride()[0] = LoadFloorMaterial();
    RigidbodyComponent& floorEntityP = scene->AddComponent<RigidbodyComponent>(floorEntity);
    floorEntityP.SetShape(CollisionShape::BoxShape({25,0.1f,25}));
    floorEntityP.Mass(0);
    floorEntityP.SetType(RigidbodyComponent::Type::Static);
    floorEntityP.NeverSleep(true);
    //floorEntityP->entity()->transform().localEulerAngles({0,0,-25});

    Entity e2 = scene->AddEntity("Cube");
    scene->GetComponent<TransformComponent>(e2).Position(Vector3(8, 0, 4));
    scene->GetComponent<TransformComponent>(e2).LocalScale(Vector3(4*1, 4*1, 4*1));
    ModelRendererComponent& _meshRenderer2 = scene->AddComponent<ModelRendererComponent>(e2);
    Assert(cubeModel != nullptr); 
    _meshRenderer2.SetModel(cubeModel);
    Assert(_meshRenderer2.GetMaterialsOverride().size() > 0);
    _meshRenderer2.GetMaterialsOverride()[0] = LoadFloorMaterial();
    
    Entity e3 = scene->AddEntity("Cube2");
    scene->GetComponent<TransformComponent>(e3).Position(Vector3(-8, 0, -4));
    scene->GetComponent<TransformComponent>(e3).LocalScale(Vector3(4*1, 4*1, 4*1));
    ModelRendererComponent& _meshRenderer3 = scene->AddComponent<ModelRendererComponent>(e3);
    Assert(cubeModel != nullptr); 
    _meshRenderer3.SetModel(cubeModel);
    Assert(_meshRenderer2.GetMaterialsOverride().size() > 0);
    _meshRenderer3.GetMaterialsOverride()[0] = LoadFloorMaterial();

    Ref<Model> charIdleModel = ResourceManager::Get().LoadByPath<Model>("Sandbox/Animations/Idle");
    Ref<Model> charRunningModel = ResourceManager::Get().LoadByPath<Model>("Sandbox/Animations/Running");
    charIdleModel->SetShader(ResourceManager::Get().LoadByPath<Shader>("Engine/Shaders/Lit.glsl"));

    Entity playerEntity = scene->AddEntity("PlayerController");
    TransformComponent& charTrans = scene->GetComponent<TransformComponent>(playerEntity);
    //charTrans.LocalScale(Vector3(0.01f));
    SkinnedModelRendererComponent& charRenderer = scene->AddComponent<SkinnedModelRendererComponent>(playerEntity);
    charRenderer.localTransform.Scale(Vector3(200));
    charRenderer.skeletonTransform.Scale(Vector3(0.01f));
    charRenderer.SetModel(charIdleModel);
    charRenderer.SetAABB(Vector3(0,0.01f,0), Vector3(0.01f/2, 0.01f, 0.01f/4));
    charRenderer.UpdatePosePalette();
    RigidbodyComponent& rb = scene->AddComponent<RigidbodyComponent>(playerEntity);
    rb.NeverSleep(true);
    rb.SetShape(CollisionShape::CapsuleShape(0.5f, 2.5f, Vector3(0, 1.25f, 0)));
    PlayerController* playerController = scene->AddComponent<ScriptComponent>(playerEntity).AddScript<PlayerController>();
    playerController->idleAnimation = charIdleModel->animationClips[0].get();
    playerController->runningAnimation = charRunningModel->animationClips[0].get();
    //rb.SetType(RigidbodyComponent::Type::Kinematic);
    LogInfo("CharModel Skeleton RestPose Size: %u", charIdleModel->skeleton.GetRestPose().Size());
    Assert(charRenderer.posePalette.size() == charIdleModel->skeleton.GetRestPose().Size());
    AnimatorComponent& charAnim = scene->AddComponent<AnimatorComponent>(playerEntity);
    charAnim.Play(charIdleModel->animationClips[0].get());

    camera = scene->AddEntity("Camera");
    CameraComponent& cam = scene->AddComponent<CameraComponent>(camera);
    cam.farClipPlane = 1000;
    scene->GetComponent<TransformComponent>(camera).LocalPosition(Vector3(0, 15, 15));
    scene->GetComponent<TransformComponent>(camera).LocalEulerAngles(Vector3(-25, 0, 0));
    //camera.AddComponent<ScriptComponent>().AddScript<CameraMovementScript>()->moveSpeed = 60;
    scene->AddComponent<ScriptComponent>(camera).AddScript<CameraController>()->lookAtTarget = playerEntity;
    
    /*Entity navmeshEntity = scene->AddEntity("Navmesh");
    NavmeshComponent& navmeshComp = navmeshEntity.AddComponent<NavmeshComponent>();
    navmeshComp.navmesh = CreateRef<Navmesh>();
    navmeshComp.navmesh->buildSettings.cellSize = 0.3f;
    navmeshComp.navmesh->buildSettings.cellHeight = 0.2f;
    navmeshComp.navmesh->buildSettings.agentHeight = 2.0f;
    navmeshComp.navmesh->buildSettings.agentRadius = 0.6f;
    navmeshComp.navmesh->buildSettings.agentMaxClimb = 0.9f;
    navmeshComp.navmesh->buildSettings.agentMaxSlope = 45.0f;
    navmeshComp.navmesh->buildSettings.regionMinSize = 8;
    navmeshComp.navmesh->buildSettings.regionMergeSize = 20;
    navmeshComp.navmesh->buildSettings.edgeMaxLen = 12.0f;
    navmeshComp.navmesh->buildSettings.edgeMaxError = 1.3f;
    navmeshComp.navmesh->buildSettings.vertsPerPoly = 6.0f;
    navmeshComp.navmesh->buildSettings.detailSampleDist = 6.0f;
    navmeshComp.navmesh->buildSettings.detailSampleMaxError = 1.0f;
    navmeshComp.navmesh->buildSettings.partitionType = SAMPLE_PARTITION_WATERSHED;
    navmeshComp.navmesh->Bake(scene, AABB(Vector3(-15.5f, 0, -12.5f), Vector3(100, 100, 100)));*/

    /*navmesh.buildSettings.cellSize = 0.3f;
    navmesh.buildSettings.cellHeight = 0.2f;
    navmesh.buildSettings.agentHeight = 2.0f;
    navmesh.buildSettings.agentRadius = 0.6f;
    navmesh.buildSettings.agentMaxClimb = 0.9f;
    navmesh.buildSettings.agentMaxSlope = 45.0f;
    navmesh.buildSettings.regionMinSize = 8;
    navmesh.buildSettings.regionMergeSize = 20;
    navmesh.buildSettings.edgeMaxLen = 12.0f;
    navmesh.buildSettings.edgeMaxError = 1.3f;
    navmesh.buildSettings.vertsPerPoly = 6.0f;
    navmesh.buildSettings.detailSampleDist = 6.0f;
    navmesh.buildSettings.detailSampleMaxError = 1.0f;
    navmesh.buildSettings.partitionType = SAMPLE_PARTITION_WATERSHED;
    navmesh.Bake(scene, AABB(Vector3Zero, Vector3One * 200.0f));*/
    
    //scene->Start();
    Application::AddModule<Editor>();
}

void CharacterControllerSample::OnUpdate(float deltaTime){}   
void CharacterControllerSample::OnRender(float deltaTime){}
void CharacterControllerSample::OnGUI(){}
void CharacterControllerSample::OnResize(int width, int height){}
void CharacterControllerSample::OnExit(){}