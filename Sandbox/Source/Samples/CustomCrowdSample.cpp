#include "OD/pch.h"
#include "CustomCrowdSample.h"
#include <imgui/imgui_internal.h>
#include "Ultis/CameraMovement.h"
#include "Ultis/Ultis.h"
#include <OD/Animation/GpuAnimationBaker.h>
#include <OD/Core/Application.h>
#include <OD/Core/Input.h>
#include <OD/Editor/Editor.h>
#include <OD/Graphics/Material.h>
#include <OD/Graphics/Model.h>
#include <OD/Graphics/Shader.h>
#include <OD/Graphics/Texture.h>
#include <OD/RenderPipeline/CameraComponent.h>
#include <OD/RenderPipeline/EnvironmentComponent.h>
#include <OD/RenderPipeline/LightComponent.h>
#include <OD/RenderPipeline/ModelRendererComponent.h>
#include <OD/RenderPipeline/RenderContext.h>

#include <OD/Animation/AnimatorHybrid.h>
#include <OD/Navmesh/Navmesh.h>
#include <OD/Platform/Platform.h>
#include <OD/Scene/SceneManager.h>
#include "OD/Scene/SceneManagerRegistration.h"
#include <taskflow/taskflow.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <random>
#include <string_view>
#include <unordered_map>

using namespace OD;

namespace {
struct CrowdNavmeshGizmoSystem : System {
    Ref<Navmesh> mesh;
    bool visible = false;

    void OnDrawGizmos(Scene&, Camera&) override {
        if(visible && mesh) mesh->DrawDebug();
    }
};

constexpr int CrowdGridSize = 32 * 2.5f;
constexpr float CrowdSpacing = 2.0f;
constexpr float CrowdHalfWidth = (CrowdGridSize / 2) * CrowdSpacing;
constexpr float PatrolRadius = 5.0f*1;
constexpr float BakeHalfWidth = std::max(110.0f, CrowdHalfWidth + PatrolRadius + 10.0f);
constexpr float CrowdAgentRadius = 0.35f*1;

uint64_t CellKey(int x, int z){
    return (uint64_t(uint32_t(x)) << 32) | uint32_t(z);
}

Vector3 Horizontal(Vector3 value){
    value.y = 0;
    return value;
}
}

struct CustomCrowdSample::Simulation {
    struct Agent {
        Entity entity;
        Vector3 position;
        Vector3 previousPosition{0};
        Vector3 velocity{0};
        Vector3 facingVelocity{0};
        Vector3 impulse{0};
        Navmesh::SurfaceLocation surface;
        NavMeshPath path;
        size_t corner = 0;
        bool bound = false;
        std::array<Vector3, 3> waypoints{};
        int waypointCount = 0;
        int destination = -1;
        float retryDelay = 0;
        float waypointWait = 0;
        float cornerBestDistance = 0;
        float timeWithoutProgress = 0;
        bool playingWalk = false;
        std::minstd_rand random;
    };

    Ref<Scene> scene;
    Ref<Navmesh> mesh;
    bool previousRuntimeGizmos = false;
    struct Animation {
        Ref<AnimatorHybridClip> clip;
        Ref<Material> material;
    };
    Animation idle;
    Animation walk;
    std::vector<Agent> agents;
    tf::Executor executor;
    bool push = false;
    Vector3 pushCenter{0};
    float pushRadius = 6.0f;
    float accumulator = 0;
    int simulationHz = 30;
};

CustomCrowdSample::CustomCrowdSample(){
    name = "CustomCrowdSample";
}

CustomCrowdSample::~CustomCrowdSample() = default;

void CustomCrowdSample::BakeFloor(Scene& scene){
    Entity entity = scene.AddEntity("Crowd Navmesh");
    auto& component = scene.AddComponent<NavmeshComponent>(entity);
    component.size = Vector3(BakeHalfWidth, 10, BakeHalfWidth);
    component.agentUpdateMode = NavmeshComponent::AgentUpdateMode::FindPath;
    component.buildSettings.useTile = false;
    component.buildSettings.agentRadius = CrowdAgentRadius;

    auto mesh = CreateRef<Navmesh>();
    const auto& size = component.size;
    if(mesh->Bake(&scene, AABB(Vector3(0), size.x, size.y, size.z),
        component.buildSettings, component.mask)){
        component.navmesh = mesh;
        simulation->mesh = mesh;
        scene.AddSystem<CrowdNavmeshGizmoSystem>();
        scene.GetSystem<CrowdNavmeshGizmoSystem>()->mesh = mesh;
    }
}

void CustomCrowdSample::OnInit(){
    simulation = std::make_unique<Simulation>();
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

    Ref<Model> model = ResourceManager::Get().LoadByPath<Model>("Sandbox/Animations/CharLowPoly.glb");
    if(!model || model->animationClips.empty() || model->meshs.empty() || model->materials.empty()){
        LogError("CustomCrowdSample requires Sandbox/Animations/CharLowPoly.glb with a mesh and animation clip");
        return;
    }
    if(model->skeleton.GetBindPose().Size() > 120){
        LogError("CustomCrowdSample supports up to 120 joints");
        return;
    }

    const auto idleClip = model->FindClipByName("Idle");
    const auto walkClip = model->FindClipByName("Walk");
    Ref<Shader> shader = ResourceManager::Get().LoadByPath<Shader>("Engine/Shaders/LitGpuAnim.glsl");
    if(!idleClip || !walkClip || !shader || !model->materials.front()){
        LogError("CustomCrowdSample requires Idle and Walk clips, a model material, and LitGpuAnim.glsl");
        return;
    }

    auto bakeAnimation = [&](const auto& clip, Simulation::Animation& animation){
        const auto texture = GpuAnimationBaker::Bake(model->skeleton, *clip);
        const auto matrices = GpuAnimationBaker::BakeSkinMatrices(model->skeleton, *clip);
        if(!texture || !matrices) return false;
        animation.clip = CreateRef<AnimatorHybridClip>(clip);
        animation.material = ResourceManager::Get().Create<Material>(*model->materials.front());
        auto& material = *animation.material;
        material.SetShader(shader);
        material.SetTexture("animTex", texture);
        material.SetTexture("skinMatrixTex", matrices);
        material.SetMatrix4("invBindPose", model->skeleton.GetInvBindPose().data(),
            static_cast<int>(model->skeleton.GetInvBindPose().size()));
        material.SetEnableInstancing(true);
        material.EnableKeyword("HybridBakedMatrices");
        return true;
    };
    if(!bakeAnimation(idleClip, simulation->idle) || !bakeAnimation(walkClip, simulation->walk)){
        LogError("CustomCrowdSample could not bake Idle and Walk");
        return;
    }

    Ref<Model> floorModel = ResourceManager::Get().LoadByPath<Model>("Sandbox/Models/plane.glb");
    if(floorModel){
        Entity floor = scene->AddEntity("Floor");
        scene->GetComponent<TransformComponent>(floor).LocalScale(Vector3(BakeHalfWidth + 5.0f));
        ModelRendererComponent& floorRenderer = scene->AddComponent<ModelRendererComponent>(floor);
        floorRenderer.SetModel(floorModel);
        floorRenderer.GetMaterialsOverride()[0] = LoadFloorMaterial();
    }

    const Vector3 obstacleSize(4, 2, 4);
    const std::array<Vector3, 9> obstacleCenters{{
        {-20, 1, -16}, {0, 1, -18}, {20, 1, -14},
        {-16, 1, 0}, {0, 1, 0}, {16, 1, 0},
        {-20, 1, 14}, {2, 1, 18}, {20, 1, 16}
    }};
    const auto cube = ResourceManager::Get().LoadByPath<Model>("Sandbox/Models/Cube.glb");
    if(!cube){
        LogError("CustomCrowdSample requires Sandbox/Models/Cube.glb for its obstacles");
        return;
    }
    for(size_t i = 0; i < obstacleCenters.size(); ++i){
        const Entity obstacle = scene->AddEntity("Crowd Obstacle " + std::to_string(i + 1));
        auto& transform = scene->GetComponent<TransformComponent>(obstacle);
        transform.Position(obstacleCenters[i]);
        transform.LocalScale(obstacleSize);
        scene->AddComponent<ModelRendererComponent>(obstacle).SetModel(cube);
        auto& modifier = scene->AddComponent<NavmeshModifierComponent>(obstacle);
        modifier.overrideArea = true;
        modifier.area = NavmeshModifierComponent::Area::NotWalkable;
    }

    BakeFloor(*scene);

    for(int x = -(CrowdGridSize / 2); x <= CrowdGridSize / 2; ++x){
        for(int z = -(CrowdGridSize / 2); z <= CrowdGridSize / 2; ++z){
            const Vector3 spawn(float(x) * CrowdSpacing, 0, float(z) * CrowdSpacing);
            const bool overlapsObstacle = std::any_of(obstacleCenters.begin(), obstacleCenters.end(),
                [&](const Vector3& center){
                    return std::abs(spawn.x - center.x) <= obstacleSize.x * 0.5f + CrowdAgentRadius &&
                        std::abs(spawn.z - center.z) <= obstacleSize.z * 0.5f + CrowdAgentRadius;
                });
            if(overlapsObstacle) continue;
            Entity actor = scene->AddEntity("GpuAnimatedActor_" + std::to_string(x) + "_" + std::to_string(z));
            scene->AddComponent<NavmeshSkipTag>(actor);
            TransformComponent& transform = scene->GetComponent<TransformComponent>(actor);
            transform.Position(spawn);

            ModelRendererComponent& renderer = scene->AddComponent<ModelRendererComponent>(actor);
            renderer.SetModel(model);
            renderer.useCustomData = true;
            for(Ref<Material>& materialOverride: renderer.GetMaterialsOverride()){
                materialOverride = simulation->idle.material;
            }

            auto& cpuRenderer = scene->AddComponent<SkinnedModelRendererComponent>(actor);
            cpuRenderer.SetModel(model);
            cpuRenderer.draw = false;
            cpuRenderer.useSkinnedData = true;
            for(Ref<Material>& materialOverride: cpuRenderer.GetMaterialsOverride()){
                materialOverride = simulation->idle.material;
            }

            auto& animator = scene->AddComponent<AnimatorHybrid>(actor);
            animator.Play(simulation->idle.clip);
            const float phase = float(rand()) / float(RAND_MAX);
            animator.SetTime(idleClip->GetStartTime() + phase * idleClip->GetDuration());
        }
    }
    Application::AddModule<Editor>(true);

    auto& sim = *simulation;
    sim.scene = scene;
    // AnimatorHybrid advances its clip only while the scene is running.
    scene->Start();
    if(!sim.mesh || !sim.scene) return;
    auto actors = sim.scene->GetRegistry().view<AnimatorHybrid, TransformComponent>();
    for(auto [entity, animator, transform]: actors.each()){
        Simulation::Agent agent{entity, transform.Position()};
        agent.random.seed(static_cast<uint32_t>(entity) + 1);
        agent.bound = sim.mesh->BindSurface(agent.position, agent.surface);
        if(agent.bound){
            agent.position = agent.surface.Position();
            agent.previousPosition = agent.position;
            transform.Position(agent.position);
            std::uniform_real_distribution<float> angle(0.0f, 6.2831853f);
            std::uniform_real_distribution<float> distance(2.0f, PatrolRadius);
            for(int attempt = 0; attempt < 24 && agent.waypointCount < 3; ++attempt){
                const float direction = angle(agent.random);
                const float radius = distance(agent.random);
                auto waypoint = agent.surface;
                if(!sim.mesh->MoveOnSurface(waypoint,
                    radius * Vector3(std::cos(direction), 0, std::sin(direction)))) continue;
                const Vector3 point = waypoint.Position();
                if(glm::length(Horizontal(point - agent.position)) < 1.0f) continue;
                const auto end = agent.waypoints.begin() + agent.waypointCount;
                const bool distinct = std::none_of(agent.waypoints.begin(), end, [&](Vector3 other){
                    return glm::length(Horizontal(point - other)) < 1.0f;
                });
                if(distinct) agent.waypoints[agent.waypointCount++] = point;
            }
        }
        sim.agents.push_back(std::move(agent));
    }
}

void CustomCrowdSample::OnExit(){
    if(simulation && simulation->scene){
        auto* gizmo = simulation->scene->GetSystem<CrowdNavmeshGizmoSystem>();
        if(gizmo && gizmo->visible){
            gizmo->visible = false;
            RenderContext::GetSettings().enableGizmosRuntime = simulation->previousRuntimeGizmos;
        }
    }
    simulation.reset();
}

void CustomCrowdSample::OnUpdate(float deltaTime){
    if(!simulation || !simulation->mesh) return;
    HandleGameWindowPush();
    auto& sim = *simulation;
    const float step = 1.0f / float(sim.simulationHz);
    const float impulseDecay = std::pow(0.85f, step * 30.0f);
    sim.accumulator = std::min(sim.accumulator + deltaTime, step * 3);
    auto parallel = [&](const auto& work){
        tf::Taskflow jobs;
        for(size_t first = 0; first < sim.agents.size(); first += 64){
            jobs.emplace([&, first]{
                const size_t end = std::min(first + 64, sim.agents.size());
                for(size_t i = first; i < end; ++i) work(i);
            });
        }
        sim.executor.run(jobs).get();
    };
    if(sim.accumulator >= step){
        parallel([&](size_t i){
            auto& agent = sim.agents[i];
            if(!agent.bound || !agent.waypointCount || agent.waypointWait > 0 ||
                agent.corner < agent.path.corners.size()) return;
            if(agent.waypointCount == 1 && !agent.path.corners.empty()) return;
            agent.retryDelay -= step;
            if(agent.retryDelay > 0) return;
            const bool excludePrevious = agent.destination >= 0 && agent.waypointCount > 1;
            std::uniform_int_distribution<int> choose(0, agent.waypointCount - 1 - int(excludePrevious));
            int next = choose(agent.random);
            if(excludePrevious && next >= agent.destination) ++next;
            agent.destination = next;
            agent.corner = 0;
            agent.timeWithoutProgress = 0;
            agent.cornerBestDistance = 0;
            if(!sim.mesh->FindPath(agent.position, agent.waypoints[next], agent.path) ||
                agent.path.status != NavMeshPathStatus::PathComplete){
                agent.path.corners.clear();
                agent.retryDelay = 0.5f;
            }
        });
    }
    if(sim.push){
        sim.push = false;
        for(auto& agent: sim.agents){
            const Vector3 offset = Horizontal(agent.position - sim.pushCenter);
            const float distance = glm::length(offset);
            if(distance < sim.pushRadius) agent.impulse += (distance > 0.001f ?
                offset / distance : Vector3(1, 0, 0)) * (8.0f * (1.0f - distance / sim.pushRadius));
        }
    }
    while(sim.accumulator >= step){
        sim.accumulator -= step;
        std::unordered_map<uint64_t, std::vector<size_t>> grid;
        const auto cell = [](float value){ return int(std::floor(value / 3.0f)); };
        for(size_t i = 0; i < sim.agents.size(); ++i){
            const auto& agent = sim.agents[i];
            if(agent.bound) grid[CellKey(cell(agent.position.x), cell(agent.position.z))].push_back(i);
        }
        const auto& neighbors = grid;
        std::vector<Vector3> proposed(sim.agents.size(), Vector3(0));
        parallel([&](size_t i){
            auto& agent = sim.agents[i];
            if(!agent.bound) return;
            agent.waypointWait = std::max(0.0f, agent.waypointWait - step);
            Vector3 desired{0}, correction{0};
            while(agent.corner < agent.path.corners.size()){
                const Vector3 offset = Horizontal(agent.path.corners[agent.corner] - agent.position);
                const float distance = glm::length(offset);
                const bool finalCorner = agent.corner + 1 == agent.path.corners.size();
                if(distance > (finalCorner ? 0.35f : 0.15f)){
                    if(agent.cornerBestDistance == 0 || distance < agent.cornerBestDistance - 0.05f){
                        agent.cornerBestDistance = distance;
                        agent.timeWithoutProgress = 0;
                    } else {
                        agent.timeWithoutProgress += step;
                    }
                    if(agent.timeWithoutProgress >= 2.0f){
                        agent.path.corners.clear();
                        agent.waypointWait = std::uniform_real_distribution<float>(0.1f, 0.5f)(agent.random);
                        break;
                    }
                    desired = offset * (std::min(3.0f, distance / step) / distance);
                    break;
                }
                ++agent.corner;
                agent.timeWithoutProgress = 0;
                agent.cornerBestDistance = 0;
                if(finalCorner){
                    std::uniform_real_distribution<float> waitTime(0.75f, 2.5f);
                    agent.waypointWait = waitTime(agent.random);
                }
            }
            const int x = cell(agent.position.x), z = cell(agent.position.z);
            for(int dz = -1; dz <= 1; ++dz){
                for(int dx = -1; dx <= 1; ++dx){
                    const auto bucket = neighbors.find(CellKey(x + dx, z + dz));
                    if(bucket == neighbors.end()) continue;
                    for(size_t j: bucket->second){
                        if(i == j) continue;
                        const auto& other = sim.agents[j];
                        const Vector3 offset = Horizontal(agent.position - other.position);
                        const float distance = glm::length(offset);
                        if(distance >= 3.0f || std::abs(agent.position.y - other.position.y) > 1.0f) continue;
                        const Vector3 away = distance > 0.001f ? offset / distance : Vector3(i < j ? -1 : 1, 0, 0);
                        correction += away * (std::max(0.0f, 1.0f - distance) * 4.0f);
                        const Vector3 relative = agent.velocity - other.velocity;
                        const float relativeSpeed = glm::dot(relative, relative);
                        if(relativeSpeed < 0.01f) continue;
                        const float t = std::clamp(-glm::dot(offset, relative) / relativeSpeed, 0.0f, 0.4f);
                        const Vector3 future = offset + relative * t;
                        const float clearance = glm::length(future);
                        if(t > 0 && clearance < 0.9f){
                            const Vector3 direction = clearance > 0.001f ? future / clearance :
                                Vector3(-relative.z, 0, relative.x) / std::sqrt(relativeSpeed);
                            correction += direction * (0.9f - clearance) * 2.0f;
                        }
                    }
                }
            }
            const float strength = glm::length(correction);
            if(strength > 5.0f) correction *= 5.0f / strength;
            proposed[i] = (desired + correction + agent.impulse) * step;
        });
        parallel([&](size_t i){
            auto& agent = sim.agents[i];
            if(!agent.bound) return;
            if(glm::dot(proposed[i], proposed[i]) > 0)
                sim.mesh->MoveOnSurface(agent.surface, proposed[i]);
            const Vector3 next = agent.surface.Position();
            agent.previousPosition = agent.position;
            agent.velocity = Horizontal(next - agent.position) / step;
            agent.facingVelocity += (agent.velocity - agent.facingVelocity) *
                (1.0f - std::exp(-8.0f * step));
            agent.position = next;
            agent.impulse *= impulseDecay;
        });
    }

    // Interpolate the rendered transforms between fixed simulation ticks.
    const float alpha = std::clamp(sim.accumulator / step, 0.0f, 1.0f);
    const float turnBlend = 1.0f - std::exp(-10.0f * deltaTime);
    for(auto& agent: sim.agents){
        if(!agent.bound) continue;
        const bool walking = agent.waypointWait <= 0 && agent.corner < agent.path.corners.size();
        if(walking != agent.playingWalk){
            agent.playingWalk = walking;
            const auto& animation = walking ? sim.walk : sim.idle;
            sim.scene->GetComponent<AnimatorHybrid>(agent.entity).Play(animation.clip);
            auto& materials = sim.scene->GetComponent<ModelRendererComponent>(agent.entity).GetMaterialsOverride();
            std::fill(materials.begin(), materials.end(), animation.material);
        }
        auto& transform = sim.scene->GetComponent<TransformComponent>(agent.entity);
        transform.Position(glm::mix(agent.previousPosition, agent.position, alpha));
        if(glm::dot(agent.facingVelocity, agent.facingVelocity) > 0.16f){
            const auto facing = math::quatLookAt(-glm::normalize(agent.facingVelocity), Vector3Up);
            transform.Rotation(math::slerp(transform.Rotation(), facing, turnBlend));
        }
    }
}

void CustomCrowdSample::HandleViewportPush(){
    const auto* editor = Application::GetModuleByType<Editor>();
    if(!editor || !editor->IsViewportActive()) return;
    if(!ImGui::IsMouseClicked(ImGuiMouseButton_Left)) return;
    const auto* viewport = ImGui::GetCurrentContext()->HoveredWindow;
    if(!viewport || std::string_view(viewport->Name) != "Viewport") return;
    const auto bounds = viewport->InnerRect;
    const auto mouse = ImGui::GetMousePos();
    if(!bounds.Contains(mouse) || bounds.GetWidth() <= 0 || bounds.GetHeight() <= 0) return;
    QueuePushFromScreenPoint(Vector2((mouse.x - bounds.Min.x) / bounds.GetWidth(),
        (mouse.y - bounds.Min.y) / bounds.GetHeight()));
}

void CustomCrowdSample::HandleGameWindowPush(){
    const auto* editor = Application::GetModuleByType<Editor>();
    if(editor && editor->IsViewportActive()) return;
    if(!Input::IsMouseButtonDown(MouseButton::Left)) return;
    if(ImGui::GetCurrentContext() && ImGui::GetIO().WantCaptureMouse) return;
    const auto size = Platform::GetWindowSize();
    if(size.x <= 0 || size.y <= 0) return;
    double x, y;
    Input::GetMousePosition(&x, &y);
    if(x < 0 || y < 0 || x >= size.x || y >= size.y) return;
    QueuePushFromScreenPoint(Vector2(float(x / size.x), float(y / size.y)));
}

void CustomCrowdSample::QueuePushFromScreenPoint(Vector2 uv){
    auto& sim = *simulation;
    if(!sim.mesh || !sim.scene || !sim.scene->Running() || SceneManager::Get().GetActiveScene() != sim.scene) return;
    const Entity cameraEntity = sim.scene->GetMainCamera();
    if(cameraEntity == EntityNull) return;
    const auto camera = sim.scene->GetComponent<CameraComponent>(cameraEntity).GetCamera();
    if(camera.width <= 0 || camera.height <= 0) return;
    const auto inverse = glm::inverse(camera.projection * camera.view);
    const Vector4 farPoint = inverse * Vector4(2.0f * uv.x - 1.0f, 1.0f - 2.0f * uv.y, 1, 1);
    if(std::abs(farPoint.w) < 0.000001f) return;
    const Vector3 direction = glm::normalize(Vector3(farPoint) / farPoint.w - camera.viewPos);
    if(std::abs(direction.y) < 0.0001f) return;
    // The sample floor is flat at y = 0.
    const float distance = -camera.viewPos.y / direction.y;
    if(distance < camera.nearClip || distance > camera.farClip) return;
    const Vector3 hit = camera.viewPos + direction * distance;
    Navmesh::SurfaceLocation surface;
    if(!sim.mesh->BindSurface(hit, surface) || glm::length(Horizontal(hit - surface.Position())) > 0.5f) return;
    sim.pushCenter = hit;
    sim.push = true;
}

void CustomCrowdSample::OnGUI(){
    if(!simulation) return;
    HandleViewportPush();
    ImGui::Begin("Custom Crowd");
    ImGui::Text("Agents: %d", int(simulation->agents.size()));
    const auto unbound = std::count_if(simulation->agents.begin(), simulation->agents.end(),
        [](const auto& agent){ return !agent.bound; });
    const auto withoutWaypoints = std::count_if(simulation->agents.begin(), simulation->agents.end(),
        [](const auto& agent){ return agent.bound && agent.waypointCount == 0; });
    ImGui::Text("Off navmesh: %d", int(unbound));
    ImGui::Text("No waypoints: %d", int(withoutWaypoints));
    const int previousHz = simulation->simulationHz;
    if(ImGui::SliderInt("Simulation Hz", &simulation->simulationHz, 15, 120)){
        simulation->accumulator *= float(previousHz) / float(simulation->simulationHz);
    }
    if(simulation->scene){
        auto* gizmo = simulation->scene->GetSystem<CrowdNavmeshGizmoSystem>();
        if(gizmo && ImGui::Checkbox("Show navmesh", &gizmo->visible)){
            auto& runtimeGizmos = RenderContext::GetSettings().enableGizmosRuntime;
            if(gizmo->visible){
                simulation->previousRuntimeGizmos = runtimeGizmos;
                runtimeGizmos = true;
            } else {
                runtimeGizmos = simulation->previousRuntimeGizmos;
            }
        }
    }
    if(!simulation->mesh) ImGui::TextUnformatted("Navmesh bake failed");
    ImGui::TextUnformatted("Click the floor in the viewport to push nearby agents.");
    ImGui::SliderFloat("Push radius", &simulation->pushRadius, 1.0f, 15.0f);
    ImGui::End();
}
