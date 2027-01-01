#include "OD/pch.h"
#include "RenderBenchmarkSample.h"
#include <OD/Core/Application.h>
#include <OD/Core/Input.h>
#include <OD/Core/Instrumentor.h>
#include <string_view>
#include <OD/Editor/Editor.h>
#include <OD/Scene/SceneManager.h>
#include <OD/RenderPipeline/StandRenderPipeline.h>
#include <OD/RenderPipeline/CameraComponent.h>
#include <OD/RenderPipeline/MeshRendererComponent.h>
#include <OD/RenderPipeline/ModelRendererComponent.h>
#include <OD/RenderPipeline/LightComponent.h>
#include <imgui/imgui.h>

using namespace OD;

namespace {
Vector3 MovingPosition(int i, float t){
    return {2.2f * (i - 7.5f), 5.f + 1.4f * std::sin(t * 2 + i * .6f), 2.f};
}
}

void RenderBenchmarkSample::OnInit(){
    const auto& args = Application::GetArgs();
    size_t arg = 2;
    auto take = [&](const char* token){
        if(arg >= args.size() || args[arg] != token) return false;
        ++arg;
        return true;
    };
    allDynamic = take("dynamic");
    const bool deferred = take("deferred");
    const bool motion = take("motion");
    take("legacy");
    take("auto");
    if(!profile && arg < args.size()){
        capture = args[arg];
        animate = allDynamic || motion;
    }
    if(profile && ImGui::GetCurrentContext()) ImGui::GetIO().IniFilename = nullptr;
    auto scene = SceneManager::Get().NewScene();
    auto& resources = ResourceManager::Get();
    auto cube = resources.LoadByPath<Model>("Sandbox/Models/Cube.glb");
    auto lit = resources.LoadByPath<Shader>("Engine/Shaders/Lit.glsl");
    auto blend = resources.LoadByPath<Shader>("Engine/Shaders/UnlitBlend.glsl");
    if(!cube || cube->meshs.empty() || cube->materials.empty() || !lit || !blend){
        LogError("Missing mesh or shader for sample 40");
        Application::SetExitCode(1);
        Application::Quit();
        return;
    }
    auto makeMaterial = [&](Vector4 color, bool transparent = false){
        auto m = resources.Create<Material>(transparent ? blend : lit);
        m->SetVector4("color", color);
        m->SetEnableInstancing(!transparent);
        if(!transparent) m->SetFloat("roughness", .42f);
        return m;
    };
    Ref<Material> colors[] = {
        makeMaterial({.035f,.16f,.26f,1}), makeMaterial({.04f,.44f,.54f,1}),
        makeMaterial({.52f,.82f,.76f,1}), makeMaterial({.96f,.37f,.09f,1})
    };
    auto gold = makeMaterial({1.f,.62f,.08f,1});
    auto glass = makeMaterial({.16f,.75f,1.f,.19f}, true);
    auto rose = makeMaterial({1.f,.12f,.28f,.23f}, true);
    auto floor = makeMaterial({.09f,.12f,.18f,1});

    auto& env = scene->AddComponent<EnvironmentComponent>(scene->AddEntity("Environment"));
    env.settings.ambient = Color{.35f,.43f,.52f,1};
    Entity sun = scene->AddEntity("Sun");
    auto& light = scene->AddComponent<LightComponent>(sun);
    light.color = {1.f,.94f,.85f,1.f};
    light.renderShadow = true;
    scene->GetComponent<TransformComponent>(sun).LocalEulerAngles({52,-32,0});
    camera = scene->AddEntity("Camera");
    auto& cam = scene->AddComponent<CameraComponent>(camera);
    cam.renderingPath = deferred ? RenderingPath::Deferred : RenderingPath::Forward;
    cam.farClipPlane = 300.f;
    cam.gpuHiZOcclusionCulling = true;
    auto& cameraTransform = scene->GetComponent<TransformComponent>(camera);
    cameraTransform.LocalPosition({10,22,34});
    cameraTransform.LocalEulerAngles({-30,16,0});

    auto mesh = [&](const char* name, Vector3 position, Vector3 scale, const Ref<Material>& material){
        auto e = scene->AddEntity(name);
        auto& transform = scene->GetComponent<TransformComponent>(e);
        transform.LocalPosition(position);
        transform.LocalScale(scale);
        auto& renderer = scene->AddComponent<MeshRendererComponent>(e);
        renderer.mesh = cube->meshs[0];
        renderer.material = material;
        renderer.boundingVolume = AABB(Vector3Zero, .5f,.5f,.5f);
        return e;
    };
    auto prop = [&](Entity e, bool stationary = true){
        if(allDynamic){
            const auto origin = scene->GetComponent<TransformComponent>(e).LocalPosition();
            props.push_back({e, origin, .21f * origin.x + .13f * origin.z});
        }else if(stationary){
            scene->AddComponent<StaticRendererComponent>(e);
        }
    };
    prop(mesh("Base", {0,-.26f,0}, {170,.5f,170}, floor));

    // No manual batch registration. Both renderer components share a mesh.
    for(int z = -48; z < 48; ++z){
        for(int x = -48; x < 48; ++x){
            if(std::abs(z) <= 2 || std::abs(x) <= 1) continue;
            const float wave = .5f + .5f * std::cos(.44f*x + 1.6f*std::sin(.27f*z));
            const float height = .55f + 5.f * wave * wave + 1.5f * std::sin(.24f*z) * std::sin(.24f*z);
            auto& material = colors[wave > .96f ? 3 : wave > .72f ? 2 : wave > .38f ? 1 : 0];
            Vector3 pos(x * 1.6f, height * .5f, z * 1.6f);
            Vector3 scale(1.39f, height, 1.39f);
            Entity e;
            if((x + z) % 2 == 0){
                e = scene->AddEntity("Model column");
                auto& t = scene->GetComponent<TransformComponent>(e);
                t.LocalPosition(pos);
                t.LocalScale(scale);
                auto& renderer = scene->AddComponent<ModelRendererComponent>(e);
                renderer.SetModel(cube);
                renderer.GetMaterialsOverride()[0] = material;
            }else{
                e = mesh("Mesh column", pos, scale, material);
            }
            prop(e);
        }
    }
    for(int i = 0; i < 16; ++i)
        moving.push_back(mesh("Moving block", MovingPosition(i,0), {1.35f,1.35f,1.35f}, gold));
    prop(mesh("Glass A", {-2,3.5f,3}, {7,7,.15f}, glass), false);
    prop(mesh("Glass B", {2,3,4}, {7,6,.15f}, rose), false);
    if(allDynamic){
        LogInfo("Dynamic workload movers=%zu static=%zu path=%s", props.size() + moving.size(),
            scene->GetRegistry().view<StaticRendererComponent>().size(), deferred ? "deferred" : "forward");
    }
    scene->Start();
    if(!profile){
        editor = new Editor(true);
        Application::AddModule(editor);
    }
    LogInfo("Sample 40 renderers=%zu profile=%d", scene->GetRendererSystems().size(), int(profile));
}

void RenderBenchmarkSample::UpdateCpuTimings(){
    const auto render = "StandRenderPipeline::Render";
    const auto sync = "RenderContext::UpdateRenderData";
    double total = 0, prep = 0;
    for(const auto& event : Instrumentor::Results()){
        std::string_view label(event.name);
        if(label == render) total += event.end - event.start;
        if(label == sync || label == "GpuDrivenRenderer::UpdateSources" ||
           label == "CameraRenderer::RunRenderDataLoop") prep += event.end - event.start;
    }
    if(total == 0) return;
    renderUs += total;
    prepUs += prep;
    if(++cpuFrames == 60){
        renderMs = renderUs / (1000.0 * cpuFrames);
        prepMs = prepUs / (1000.0 * cpuFrames);
        cpuFrames = 0;
        renderUs = prepUs = 0;
    }
}

void RenderBenchmarkSample::OnUpdate(float dt){
    auto scene = SceneManager::Get().GetActiveScene();
    if(!scene || (!profile && !editor)) return;
    if(!profile){
        UpdateCpuTimings();
        if(Input::IsKeyDown(KeyCode::P)) animate = !animate;
    }
    if(animate && scene->Running()){
        OD_PROFILE_SCOPE("RenderBenchmarkSample::Animate");
        time += (profile || (allDynamic && !capture.empty())) ? 1.f / 60.f : dt;
        for(const auto& prop : props){
            if(!scene->IsValid(prop.entity)) continue;
            const float a = prop.phase + time * 1.5f;
            Vector3 offset(.24f * std::cos(a), 0, .24f * std::sin(a));
            scene->GetComponent<TransformComponent>(prop.entity).LocalPosition(prop.origin + offset);
        }
        for(int i = 0; i < static_cast<int>(moving.size()); ++i){
            if(!scene->IsValid(moving[i])) continue;
            auto pos = MovingPosition(i, time);
            if(allDynamic) pos.z += .24f * std::cos(time * 2 + i * .6f);
            scene->GetComponent<TransformComponent>(moving[i]).LocalPosition(pos);
        }
    }
    if(++frames == 8){
        if(profile){
            const auto& view = scene->GetComponent<CameraComponent>(camera).GetCamera();
            LogInfo("Benchmark camera %dx%d", view.width, view.height);
        }
        if(!capture.empty()) editor->RequestViewportCapture(capture, true);
    }
}

void RenderBenchmarkSample::OnGUI(){
    auto scene = SceneManager::Get().GetActiveScene();
    if(!scene || profile) return;
    ImGui::Begin("Standard pipeline / 40");
    if(renderMs > 0){
        ImGui::Text("CPU render (60 frames)  %.3f ms", renderMs);
        ImGui::Text("  including preparation  %.3f ms", prepMs);
    }
    if(allDynamic) ImGui::Text("Dynamic objects %zu", props.size() + moving.size());
    ImGui::Checkbox(allDynamic ? "Animate all (P)" : "Animate blocks (P)", &animate);
    if(scene->IsValid(camera) && scene->HasComponent<CameraComponent>(camera)){
        auto& cam = scene->GetComponent<CameraComponent>(camera);
        bool deferred = cam.renderingPath == RenderingPath::Deferred;
        if(ImGui::Checkbox("Deferred", &deferred)) cam.renderingPath = deferred ? RenderingPath::Deferred : RenderingPath::Forward;
    }
    ImGui::End();
}
