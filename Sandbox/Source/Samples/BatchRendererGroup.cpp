#include "OD/pch.h"
#include <OD/Core/Instrumentor.h>
#include "BatchRendererGroup.h"
#include <OD/Core/Application.h>
#include <OD/Core/Input.h>
#include <OD/Editor/Editor.h>
#include <OD/Graphics/Model.h>
#include <OD/Graphics/Material.h>
#include <OD/Graphics/Mesh.h>
#include <OD/Scene/SceneManager.h>
#include <OD/RenderPipeline/CameraComponent.h>
#include <OD/RenderPipeline/EnvironmentComponent.h>
#include <OD/RenderPipeline/LightComponent.h>
#include <imgui/imgui.h>
#include <cmath>

namespace {

OD::AABB MakeInstanceBounds(const OD::Vector3& position) {
    return OD::AABB(position, 0.5f, 0.5f, 0.5f);
}

void RunBatchRendererGroupPerformanceTest(tf::Executor& executor){
    using namespace OD;
    constexpr uint32_t batchCount = 4;
    constexpr uint32_t instancesPerBatch = 8192;
    constexpr uint32_t instancesPerChunk = 128;
    constexpr int measuredIterations = 25;

    BatchRendererGroup performanceBatch;
    std::vector<BatchID> batchIds(batchCount);
    for (uint32_t batchIndex = 0; batchIndex < batchCount; ++batchIndex) {
        batchIds[batchIndex] = performanceBatch.AddBatch(4000 + batchIndex);
        performanceBatch.ReserveInstances(batchIds[batchIndex], instancesPerBatch);
    }

    tf::Taskflow instanceGenerationTaskflow;
    float instanceGenerationMs = 0.0f;
    {
        SimpleTimer timer([&](float elapsedMs) { instanceGenerationMs = elapsedMs; });
        for (uint32_t batchIndex = 0; batchIndex < batchCount; ++batchIndex) {
            instanceGenerationTaskflow.emplace([&, batchIndex]() {
                const BatchID batchId = batchIds[batchIndex];
                for (uint32_t instanceIndex = 0; instanceIndex < instancesPerBatch; ++instanceIndex) {
                    const uint32_t chunkId = instanceIndex / instancesPerChunk;
                    const Vector3 position(
                        static_cast<float>(instanceIndex % instancesPerChunk),
                        static_cast<float>(chunkId),
                        static_cast<float>(batchIndex)
                    );
                    const uint32_t meshId = instanceIndex % 32;
                    const uint32_t materialId = (instanceIndex / 32) % 8;
                    performanceBatch.AddInstance(batchId, meshId, materialId, chunkId, MakeInstanceBounds(position));
                }
            });
        }
        executor.run(instanceGenerationTaskflow).get();
    }

    LogInfo("BRG performance: generated %u instances in %.3f ms",
        batchCount * instancesPerBatch, instanceGenerationMs);
#ifdef OD_BRG_OMIT_BATCH_ID_FROM_COMMAND_KEY
    LogInfo("BRG command key benchmark mode: BatchID omitted (grouping scoped per batch)");
#else
    LogInfo("BRG command key benchmark mode: BatchID included");
#endif

    Frustum benchmarkView;
    benchmarkView.leftFace = Plane(glm::vec4(1.0f, 0.0f, 0.0f, 2.0f));
    benchmarkView.rightFace = Plane(glm::vec4(-1.0f, 0.0f, 0.0f, 31.0f));
    benchmarkView.bottomFace = Plane(glm::vec4(0.0f, 1.0f, 0.0f, 2.0f));
    benchmarkView.topFace = Plane(glm::vec4(0.0f, -1.0f, 0.0f, 31.0f));
    benchmarkView.nearFace = Plane(glm::vec4(0.0f, 0.0f, 1.0f, 2.0f));
    benchmarkView.farFace = Plane(glm::vec4(0.0f, 0.0f, -1.0f, 4.0f));
    const BatchRendererGroup::ChunkCullFunction passChunk = [](BatchID, uint32_t, const AABB& chunkBounds, const Frustum& view){
        return chunkBounds.isOnFrustumSIMD(view);
    };
    const BatchRendererGroup::InstanceCullFunction passInstance = [](BatchID, uint32_t, uint32_t, const BatchRendererGroup::Instance& instance, const Frustum& view){
        return instance.bounds.isOnFrustumSIMD(view);
    };

    BatchRendererGroup::DrawCommandList synchronousCommands;
    performanceBatch.BuildDrawCommands(benchmarkView, synchronousCommands, passChunk, passInstance);
    float synchronousTotalMs = 0.0f;
    {
        SimpleTimer timer([&](float elapsedMs) { synchronousTotalMs = elapsedMs; });
        for (int iteration = 0; iteration < measuredIterations; ++iteration) {
            performanceBatch.BuildDrawCommands(benchmarkView, synchronousCommands, passChunk, passInstance);
        }
    }
    LogInfo(
        "BRG sync command generation: avg %.3f ms over %d iterations; commands=%zu visible=%zu",
        synchronousTotalMs / measuredIterations, measuredIterations,
        synchronousCommands.commands.size(), synchronousCommands.visibleInstances.size()
    );

    BatchRendererGroup::DrawCommandList taskflowCommands;
    tf::Taskflow cullingTaskflow;
    const tf::Task taskflowBuild = performanceBatch.BuildDrawCommandsTaskflow(cullingTaskflow, benchmarkView, taskflowCommands, passChunk, passInstance);
    executor.run(cullingTaskflow).get();
    cullingTaskflow.clear();
    (void)taskflowBuild;

    float taskflowTotalMs = 0.0f;
    {
        SimpleTimer timer([&](float elapsedMs) { taskflowTotalMs = elapsedMs; });
        for (int iteration = 0; iteration < measuredIterations; ++iteration) {
            cullingTaskflow.clear();
            const tf::Task build = performanceBatch.BuildDrawCommandsTaskflow(cullingTaskflow, benchmarkView, taskflowCommands, passChunk, passInstance);
            executor.run(cullingTaskflow).get();
            (void)build;
        }
    }
    LogInfo(
        "BRG Taskflow command generation: avg %.3f ms over %d iterations; commands=%zu visible=%zu",
        taskflowTotalMs / measuredIterations, measuredIterations,
        taskflowCommands.commands.size(), taskflowCommands.visibleInstances.size()
    );
}

void RunBatchRendererGroupParallelAddTest(tf::Executor& executor) {
    using namespace OD;
    constexpr uint32_t batchCount = 4;
    constexpr uint32_t instancesPerBatch = 512;

    BatchRendererGroup testBatch;
    std::vector<BatchID> batchIds(batchCount);
    std::vector<uint32_t> addedCounts(batchCount, 0);
    for (uint32_t batchIndex = 0; batchIndex < batchCount; ++batchIndex) {
        batchIds[batchIndex] = testBatch.AddBatch(5000 + batchIndex);
    }

    tf::Taskflow addTasks;
    float parallelAddMs = 0.0f;
    {
        SimpleTimer timer([&](float elapsedMs) { parallelAddMs = elapsedMs; });
        for (uint32_t batchIndex = 0; batchIndex < batchCount; ++batchIndex) {
            addTasks.emplace([&, batchIndex]() {
                const BatchID batchId = batchIds[batchIndex];
                for (uint32_t instanceIndex = 0; instanceIndex < instancesPerBatch; ++instanceIndex) {
                    const uint32_t chunkId = instanceIndex / 64;
                    const Vector3 position(
                        static_cast<float>(instanceIndex % 64),
                        static_cast<float>(chunkId),
                        static_cast<float>(batchIndex));
                    const uint32_t result = testBatch.AddInstance(
                        batchId, 1, 2, chunkId, MakeInstanceBounds(position));
                    if (result != INVALID_RESOURCE_ID) ++addedCounts[batchIndex];
                }
            });
        }
        executor.run(addTasks).get();
    }
    LogInfo("BRG parallel AddInstance test: generated %u instances in %.3f ms",
        batchCount * instancesPerBatch, parallelAddMs);

    bool passed = true;
    for (uint32_t batchIndex = 0; batchIndex < batchCount; ++batchIndex) {
        const auto* instances = testBatch.GetBatchInstances(batchIds[batchIndex]);
        const bool batchPassed = instances
            && instances->size() == instancesPerBatch
            && addedCounts[batchIndex] == instancesPerBatch;
        passed = passed && batchPassed;
        LogInfo("BRG parallel AddInstance test: batch=%u added=%u stored=%zu result=%s",
            batchIds[batchIndex], addedCounts[batchIndex],
            instances ? instances->size() : 0, batchPassed ? "PASS" : "FAIL");
    }
    LogInfo("BRG parallel AddInstance test overall: %s", passed ? "PASS" : "FAIL");
}

}

namespace {
constexpr unsigned Side = 144;

struct Column {
    OD::Matrix4 matrix;
    OD::AABB bounds;
    unsigned color;
};

Column MakeColumn(unsigned x, unsigned z, float phase){
    using namespace OD;
    const float u = x - (Side - 1) * .5f, v = z - (Side - 1) * .5f;
    const float r = std::sqrt(u*u + v*v);
    const float wave = .5f + .5f * std::cos(.32f*r + .8f * std::sin(.14f*u) - phase);
    const float h = .5f + 5.f * wave * wave + 1.8f * (1.f + std::sin(.15f*v + .08f*u));
    const Vector3 center(u, h * .5f, v);
    return {math::translate(center) * math::scale(Vector3(.91f, h, .91f)),
        AABB(center, .455f, h * .5f, .455f), wave > .94f ? 3u : wave > .7f ? 2u : wave > .35f ? 1u : 0u};
}
}

void BatchRendererGroupSample::OnInit() {
    using namespace OD;
    LogInfo("BatchRendererGroup sample: generating CPU draw commands");

    const BatchID firstBatch = batch.AddBatch(1000);
    const BatchID secondBatch = batch.AddBatch(2000);
    const BatchID thirdBatch = batch.AddBatch(3000);

    // Repeated (mesh, material) IDs in different visible chunks become one command.
    batch.AddInstance(firstBatch, 10, 20, 10, MakeInstanceBounds(Vector3(-1, 0, 0)));
    batch.AddInstance(firstBatch, 10, 20, 10, MakeInstanceBounds(Vector3(1, 0, 0)));
    batch.AddInstance(firstBatch, 10, 20, 10, MakeInstanceBounds(Vector3(-2, 0, 0)));
    batch.AddInstance(firstBatch, 11, 20, 10, MakeInstanceBounds(Vector3(-1, 1, 0)));
    batch.AddInstance(firstBatch, 10, 20, 30, MakeInstanceBounds(Vector3(-3, 0, 0)));
    batch.AddInstance(secondBatch, 10, 20, 10, MakeInstanceBounds(Vector3(0, 0, 1)));
    batch.AddInstance(thirdBatch, 10, 20, 10, MakeInstanceBounds(Vector3(0, 1, 0)));

    // Chunk 20 is rejected by the custom CPU callback.
    batch.AddInstance(firstBatch, 10, 20, 20, MakeInstanceBounds(Vector3(100, 0, 0)));
    batch.AddInstance(secondBatch, 10, 20, 20, MakeInstanceBounds(Vector3(101, 0, 0)));
    batch.AddInstance(thirdBatch, 10, 20, 20, MakeInstanceBounds(Vector3(102, 0, 0)));

    const Frustum sampleView{};
    BatchRendererGroup::DrawCommandList commands;
    tf::Taskflow cullingTaskflow;
    tf::Executor executor;
    const tf::Task buildComplete = batch.BuildDrawCommandsTaskflow(
        cullingTaskflow, sampleView, commands,
        [](BatchID, uint32_t chunkId, const AABB&, const Frustum&) {
            return chunkId == 10 || chunkId == 30;
        },
        [](BatchID, uint32_t, uint32_t, const BatchRendererGroup::Instance& instance, const Frustum&) {
            return instance.bounds.center.x <= 0.0f;
        }
    );
    executor.run(cullingTaskflow).get();

    LogInfo("Generated draw command count: %zu", commands.commands.size());
    for (const auto& command : commands.commands) {
        LogInfo(
            "DrawCommand batch=%u mesh=%u material=%u visibleOffset=%u visibleCount=%u buffer=%u",
            command.batchId, command.meshId, command.materialId,
            command.visibleInstanceOffset, command.instanceCount, command.instanceBuffer
        );
        const uint32_t visibleEnd = command.visibleInstanceOffset + command.instanceCount;
        for (uint32_t visibleIndex = command.visibleInstanceOffset; visibleIndex < visibleEnd; ++visibleIndex) {
            LogInfo("  visible batch buffer index=%u", commands.visibleInstances[visibleIndex]);
        }
    }

    RunBatchRendererGroupParallelAddTest(executor);
    RunBatchRendererGroupPerformanceTest(executor);

    const auto& args = Application::GetArgs();
    auto scene = SceneManager::Get().NewScene();
    camera = scene->AddEntity("BRG camera");
    auto& cam = scene->AddComponent<CameraComponent>(camera);
    cam.farClipPlane = 320.f;
    cam.gpuHiZOcclusionCulling = true;
    cam.cleanColor = Vector4(.04f, .075f, .11f, 1.f);
    auto& transform = scene->GetComponent<TransformComponent>(camera);
    transform.LocalPosition(Vector3(20, 32, 43));
    transform.LocalEulerAngles(Vector3(-34, 24, 0));
    scene->AddComponent<EnvironmentComponent>(scene->AddEntity("Sky")).settings.ambient = Color{.28f,.34f,.42f,1};
    auto sun = scene->AddEntity("Sun");
    auto& light = scene->AddComponent<LightComponent>(sun);
    light.renderShadow = true;
    light.color = {1.f,.94f,.82f,1.f};
    scene->GetComponent<TransformComponent>(sun).LocalEulerAngles(Vector3(48,-38,0));

    auto& resources = ResourceManager::Get();
    auto model = resources.LoadByPath<Model>("Sandbox/Models/Cube.glb");
    auto shader = resources.LoadByPath<Shader>("Engine/Shaders/Lit.glsl");
    if(!model || model->meshs.empty() || !shader){
        LogError("Missing BRG sample assets");
        Application::SetExitCode(1);
        Application::Quit();
        return;
    }
    const Vector4 colors[] = {{.018f,.055f,.13f,1}, {.02f,.24f,.38f,1}, {.05f,.62f,.56f,1}, {1.f,.52f,.105f,1}};
    Ref<Material> materials[4];
    for(int i = 0; i < 4; ++i){
        materials[i] = resources.Create<Material>(shader);
        materials[i]->SetVector4("color", colors[i]);
        materials[i]->SetFloat("roughness", .48f);
    }
    group = BatchRendererGroup::Attach(*scene, scene->AddEntity("BRG columns"));
    grid = group->AddBatch();
    group->ReserveInstances(grid, Side * Side);
    for(unsigned z = 0; z < Side; ++z){
        for(unsigned x = 0; x < Side; ++x){
            auto c = MakeColumn(x, z, 0);
            group->AddInstance(grid, model->meshs[0], materials[c.color], (z / 12) * 12 + x / 12, c.matrix, c.bounds);
        }
    }
    if(args.size() > 2){
        group->settings.gpuCulling = args[2] == "gpu" || args[2] == "deferred";
        group->settings.forceFallback = args[2] == "fallback";
        if(args[2] == "deferred") cam.renderingPath = RenderingPath::Deferred;
    }
    if(args.size() > 3){
        capture = args[3];
        animate = false;
    }
    scene->Start();
    editor = new Editor(true);
    Application::AddModule(editor);
}

void BatchRendererGroupSample::OnUpdate(float delta){
    using namespace OD;
    if(!group) return;
    if(Input::IsKeyDown(KeyCode::G)) group->settings.gpuCulling = !group->settings.gpuCulling;
    if(Input::IsKeyDown(KeyCode::F)) group->settings.forceFallback = !group->settings.forceFallback;
    if(Input::IsKeyDown(KeyCode::P)) animate = !animate;
    if(animate){
        time += delta;
        // Only a narrow strip moves. The other transforms stay resident.
        for(unsigned z = Side/2; z < Side/2 + 3; ++z){
            for(unsigned x = 0; x < Side; ++x){
                const auto c = MakeColumn(x, z, time * 2.f);
                group->UpdateInstance(grid, z * Side + x, c.matrix, c.bounds);
            }
        }
    }
    if(++frames == 6){
        const auto& stats = group->GetStats();
        LogInfo("BRG frame camera=%u shadow=%u CPU-visible=%u GPU-candidates=%u fallback=%u transform-bytes=%zu",
            stats.cameraCommands, stats.shadowCommands, stats.visibleInstances, stats.gpuCandidates,
            stats.fallbackInstances, stats.uploadedInstanceBytes);
        if(!capture.empty()) editor->RequestViewportCapture(capture, true);
    }
}
void BatchRendererGroupSample::OnRender(float) {}
void BatchRendererGroupSample::OnGUI(){
    if(!group) return;
    const auto& s = group->GetStats();
    ImGui::Begin("Batch Renderer Group");
    ImGui::Text("%u columns   |   144 chunks", Side * Side);
    ImGui::Checkbox("GPU culling (G)", &group->settings.gpuCulling);
    ImGui::Checkbox("Traditional draws (F)", &group->settings.forceFallback);
    ImGui::Checkbox("Animate strip (P)", &animate);
    ImGui::Checkbox("Cast shadows", &group->settings.castShadows);
    ImGui::Text("Camera %u   Shadows %u", s.cameraCommands, s.shadowCommands);
    ImGui::Text("CPU visible %u   GPU candidates %u", s.visibleInstances, s.gpuCandidates);
    ImGui::Text("Fallback %u   Instance upload %zu B", s.fallbackInstances, s.uploadedInstanceBytes);
    ImGui::End();
}
void BatchRendererGroupSample::OnResize(int, int) {}
void BatchRendererGroupSample::OnExit() { group.reset(); }
