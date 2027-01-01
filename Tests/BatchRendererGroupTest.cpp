#include <OD/pch.h>
#include <gtest/gtest.h>
#include <OD/RenderPipeline/RenderData.h>
#include <OD/Graphics/Material.h>
#include <OD/Graphics/Mesh.h>
#include <OD/Graphics/Framebuffer.h>
#include <OD/RenderPipeline/GpuDrivenRenderer.h>
#include <OD/RenderPipeline/BatchRendererGroup.h>
#include <OD/RenderPipeline/StandRenderPipeline.h>
#include <OD/Graphics/Graphics.h>
#include <OD/Graphics/ComputeBuffer.h>
#include <OD/Scene/Scene.h>
#include <OD/CoreModulesStartup.h>
#include <OD/RenderPipeline/RenderContext.h>
#include <taskflow/taskflow.hpp>
#if defined(_WIN32) && defined(OpenGL46) && !defined(TestNewGPU_API)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#undef GetCurrentTime
#endif

namespace OD {
namespace {

Frustum MakeRejectedFrustum(){
    Frustum frustum;
    const Plane reject(glm::vec4(1.0f, 0.0f, 0.0f, -10.0f));
    frustum.leftFace = reject;
    frustum.rightFace = reject;
    frustum.topFace = reject;
    frustum.bottomFace = reject;
    frustum.nearFace = reject;
    frustum.farFace = reject;
    return frustum;
}

TEST(BatchRendererGroupTest, StableSlotsAndReusableVisibilityGraph){
    BatchRendererGroup group;
    const auto a = group.AddBatch(100), b = group.AddBatch(200);
    const AABB inside(Vector3(12,0,0), .5f,.5f,.5f);
    const AABB outside(Vector3(0), .5f,.5f,.5f);
    group.AddInstance(a, 1, 2, 0, outside);
    group.AddInstance(a, 1, 2, 0, inside);
    group.AddInstance(a, 1, 2, 1, inside);
    group.AddInstance(b, 1, 2, 0, inside);
    const auto view = MakeRejectedFrustum();
    BatchRendererGroup::DrawCommandList sync, jobs;
    group.BuildDrawCommands(view, sync);
    ASSERT_EQ(sync.commands.size(), 2u);
    EXPECT_EQ(sync.commands[0].instanceCount, 2u);
    EXPECT_EQ(sync.commands[1].visibleInstanceOffset, 2u);
    EXPECT_EQ(sync.commands[1].instanceBuffer, 200u);
    tf::Executor executor(2);
    tf::Taskflow graph;
    group.BuildDrawCommandsTaskflow(graph, view, jobs);
    for(int i = 0; i < 2; ++i){
        executor.run(graph).get();
        EXPECT_EQ(sync.visibleInstances, jobs.visibleInstances);
        ASSERT_EQ(jobs.commands.size(), sync.commands.size());
    }
    graph.clear();
    EXPECT_TRUE(group.RemoveInstance(a, 1));
    EXPECT_FALSE(group.RemoveInstance(a, 1));
    EXPECT_FALSE(group.UpdateInstance(a, 1, inside));
    EXPECT_TRUE(group.UpdateInstance(a, 0, Matrix4(1.f), inside));
    EXPECT_EQ(group.GetInstanceData(a, 0)->center.x, 12.f);
    EXPECT_TRUE(group.RemoveBatch(b));
    EXPECT_NE(group.AddBatch(), b);
    group.BuildDrawCommands(view, sync);
    ASSERT_EQ(sync.commands.size(), 1u);
    EXPECT_EQ(sync.commands[0].instanceCount, 2u);
    std::sort(sync.visibleInstances.begin(), sync.visibleInstances.end());
    EXPECT_EQ(sync.visibleInstances, (std::vector<uint32_t>{0,2}));
    EXPECT_EQ(group.GetChunkBounds(a, 0)->center.x, 12.f);
}

#if defined(_WIN32) && defined(OpenGL46) && !defined(TestNewGPU_API)
class BatchRendererGraphicsTest : public ::testing::Test {
protected:
    static void SetUpTestSuite(){ CoreModulesInit(); }
    static void TearDownTestSuite(){ CoreModulesShutdown(); }
};

TEST_F(BatchRendererGraphicsTest, BatchRendererGroupCameraShadowAndFallback){
    Scene scene(true);
    auto mesh = ResourceManager::Get().Create<Mesh>();
    mesh->vertices = {{-.18f,-.25f,.4f}, {.18f,-.25f,.4f}, {0,.25f,.4f}};
    mesh->indices = {0,1,2};
    mesh->Submit();
    auto& resources = ResourceManager::Get();
    auto material = resources.Create<Material>(resources.LoadByPath<Shader>("Engine/Shaders/Unlit.glsl"));
    auto shadow = resources.Create<Material>(resources.LoadByPath<Shader>("Engine/Shaders/ShadowMap.glsl"));
    auto group = BatchRendererGroup::Attach(scene, scene.AddEntity("Explicit"));
    auto batch = group->AddBatch();
    auto add = [&](float x){
        return group->AddInstance(batch, mesh, material, 0, glm::translate(Matrix4(1), Vector3(x,0,0)),
            AABB(Vector3(x,0,.4f), .18f,.25f,.01f));
    };
    add(-.5f);
    add(.5f);
    GpuDrivenRenderer renderer;
    CameraRenderPass pass{};
    pass.renderingPath = RenderingPath::Forward;
    Graphics::SetCamera(pass.camera);
    FrameBufferSpecification spec{64, 32};
    spec.colorAttachments = {{FramebufferTextureFormat::RGBA8}};
    spec.depthAttachment = {FramebufferTextureFormat::DEPTH_COMPONENT32F};
    Framebuffer target(spec);
    ASSERT_TRUE(target.IsValid());
    auto read = reinterpret_cast<PFNGLREADPIXELSPROC>(GetProcAddress(GetModuleHandleW(L"opengl32.dll"), "glReadPixels"));
    ASSERT_NE(read, nullptr);
    unsigned x,y,w,h;
    Graphics::GetViewport(&x,&y,&w,&h);
    Graphics::SetViewport(0,0,64,32);
    std::vector<RenderData> fallback;
    auto prepare = [&](){
        fallback.clear();
        renderer.Prepare(pass, shadow);
        renderer.PrepareGroups(scene, pass, shadow, fallback);
    };
    for(bool gpu : {false, true}){
        group->settings.gpuCulling = gpu;
        prepare();
        EXPECT_TRUE(fallback.empty());
        EXPECT_EQ(group->GetStats().cameraCommands, 1u);
        EXPECT_EQ(group->GetStats().gpuCandidates, gpu ? 2u : 0u);
        EXPECT_EQ(group->GetStats().visibleInstances, gpu ? 0u : 2u);
        EXPECT_EQ(group->GetStats().uploadedInstanceBytes, gpu ? 0u : 192u);
        for(bool shadowPass : {true, false}){
            Graphics::BeginFramebuffer(target);
            if(shadowPass) renderer.DrawShadows(pass.camera.frustum);
            else renderer.Draw();
            std::array<float,64> row{};
            read(0,16,64,1,GL_DEPTH_COMPONENT,GL_FLOAT,row.data());
            Graphics::EndFramebuffer();
            EXPECT_LT(row[16], .99f);
            EXPECT_GT(row[32], .99f);
            EXPECT_LT(row[48], .99f);
        }
    }
    // The left triangle is outside this camera, but inside the shadow frustum.
    pass.camera.frustum.leftFace = Plane(Vector4(1,0,0,0));
    for(bool gpu : {false, true}){
        group->settings.gpuCulling = gpu;
        prepare();
        for(bool shadowPass : {true, false}){
            Graphics::BeginFramebuffer(target);
            if(shadowPass) renderer.DrawShadows(Frustum{});
            else renderer.Draw();
            std::array<float,64> row{};
            read(0,16,64,1,GL_DEPTH_COMPONENT,GL_FLOAT,row.data());
            Graphics::EndFramebuffer();
            if(shadowPass) EXPECT_LT(row[16], .99f);
            else EXPECT_GT(row[16], .99f);
            EXPECT_LT(row[48], .99f);
        }
    }
    Graphics::SetViewport(x,y,w,h);
    int calls = 0;
    group->onCull = [&](const BatchRendererGroup::View& view, BatchRendererGroup::DrawCommandList& output){
        ++calls;
        output.visibleInstances = {1, 9999};
        output.commands.push_back({batch, mesh->GetId(), material->GetId(), INVALID_RESOURCE_ID, 0, 2});
    };
    prepare();
    EXPECT_EQ(calls, 1);
    EXPECT_EQ(group->GetStats().visibleInstances, 1u);
    EXPECT_EQ(group->GetStats().gpuCandidates, 0u);
    group->onCull = {};
    group->RemoveInstance(batch, 0);
    group->UpdateInstance(batch, 1, Matrix4(1), AABB(Vector3(0), 1,1,1));
    prepare();
    EXPECT_EQ(group->GetStats().uploadedInstanceBytes, 96u);
    EXPECT_EQ(group->GetStats().gpuCandidates, 1u);
    auto external = CreateRef<ComputeBuffer>(2 * sizeof(BatchRendererGroup::InstanceData));
    EXPECT_FALSE(group->SetExternalBuffer(batch, external, 3));
    EXPECT_TRUE(group->SetExternalBuffer(batch, external, 2));
    external->SetData(group->GetInstanceData(batch, 1), 96, 96);
    EXPECT_EQ(add(0), INVALID_RESOURCE_ID);
    prepare();
    EXPECT_EQ(group->GetStats().uploadedInstanceBytes, 0u);
    EXPECT_TRUE(group->SetExternalBuffer(batch, {}, 0));
    prepare();
    EXPECT_EQ(group->GetStats().uploadedInstanceBytes, 192u);
    group->settings.forceFallback = true;
    prepare();
    EXPECT_EQ(fallback.size(), 1u);
    pass.cullingMask = 0;
    prepare();
    EXPECT_TRUE(fallback.empty());
    EXPECT_EQ(group->GetStats().cameraCommands, 0u);
}

#endif
} // namespace
} // namespace OD
