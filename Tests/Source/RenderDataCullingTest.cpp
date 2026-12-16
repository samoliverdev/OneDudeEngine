#include <gtest/gtest.h>
#include <OD/RenderPipeline/RenderData.h>
#include <OD/RenderPipeline/ModelRendererComponent.h>
#include <OD/Graphics/Material.h>
#include <OD/Graphics/Mesh.h>
#include <OD/Graphics/Framebuffer.h>
#include <OD/RenderPipeline/GpuDrivenRenderer.h>
#include <OD/RenderPipeline/MeshRendererComponent.h>
#include <OD/Graphics/Graphics.h>
#include <OD/Scene/Scene.h>
#include <OD/CoreModulesStartup.h>
#include <OD/Animation/Animator.h>
#include <OD/RenderPipeline/CameraComponent.h>
#include <OD/RenderPipeline/EnvironmentComponent.h>
#include <OD/RenderPipeline/RenderContext.h>
#include <taskflow/taskflow.hpp>
#include <cereal/archives/json.hpp>
#include <imgui/imgui.h>
#include <filesystem>
#include <fstream>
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

TEST(RenderDataCullingTest, BuildsIndependentVisibilityBits){
    AABB bounds(Vector3(0.0f), 1.0f, 1.0f, 1.0f);
    const std::vector<RenderDataCullingView> views = {
        {Frustum{}, 1u << 0},
        {MakeRejectedFrustum(), 1u << 2},
        {Frustum{}, 1u << 20}
    };

    EXPECT_EQ(ComputeRenderDataCullingMask(bounds, views, false), (1u << 0) | (1u << 20));
}

TEST(RenderDataCullingTest, AlwaysDrawSetsEveryActiveVisibilityBit){
    AABB bounds(Vector3(0.0f), 1.0f, 1.0f, 1.0f);
    const std::vector<RenderDataCullingView> views = {
        {MakeRejectedFrustum(), 1u << 0},
        {Frustum{}, 1u << 4},
        {MakeRejectedFrustum(), 1u << 20}
    };

    EXPECT_EQ(ComputeRenderDataCullingMask(bounds, views, true), (1u << 0) | (1u << 4) | (1u << 20));
}

TEST(RenderDataCullingTest, EmptyViewsProduceAnEmptyMask){
    AABB bounds(Vector3(0.0f), 1.0f, 1.0f, 1.0f);
    const std::vector<RenderDataCullingView> views;

    EXPECT_EQ(ComputeRenderDataCullingMask(bounds, views, false), 0u);
    EXPECT_EQ(ComputeRenderDataCullingMask(bounds, views, true), 0u);
}

TEST(RenderDataCullingTest, NamedLodsSelectOneAvailableLevelPerCamera){
    auto model = CreateRef<Model>();
    ModelRendererComponent renderer;
    renderer.SetModel(model);
    for(const char* name: {"Tree_LOD10", "Trunk_LOD0", "Leaves_LOD0", "Ornaments", "Tree_LOD2"}){
        model->renderTargets.push_back({0, 0, 0, Model::ParseLodLevel(name)});
    }
    model->RebuildLodLevels();
    EXPECT_EQ(model->GetLodLevels(), (std::vector<int>{0, 2, 10}));
    EXPECT_EQ(Model::ParseLodLevel("Tree_LOD1_extra"), -1);
    EXPECT_EQ(Model::ParseLodLevel("Tree_LOD999999999999"), -1);
    EXPECT_EQ(renderer.GetLodRange(2).x, -1);
    renderer.useLods = true;
    EXPECT_EQ(renderer.GetLodRange(-1).x, -1);
    renderer.lodThresholdsPermille = {500, 125};

    Camera camera;
    camera.projection = glm::perspective(glm::radians(90.0f), 1.0f, 0.1f, 100.0f);
    auto visible = [&](int level, float distance){
        RenderData data;
        data.aabb = AABB(Vector3(0, 0, -distance), 1, 1, 1);
        data.lodRange = renderer.GetLodRange(level);
        return data.MatchesLod(camera);
    };
    EXPECT_TRUE(visible(0, 1));
    EXPECT_FALSE(visible(2, 1));
    EXPECT_FALSE(visible(0, 4));
    EXPECT_TRUE(visible(2, 4));
    EXPECT_FALSE(visible(10, 4));
    EXPECT_TRUE(visible(10, 12));
    EXPECT_TRUE(visible(-1, 12));
    camera.projection = glm::ortho(-2.f, 2.f, -2.f, 2.f, 0.1f, 100.f);
    EXPECT_TRUE(visible(0, 2));
    EXPECT_TRUE(visible(0, 12));
    EXPECT_FALSE(visible(2, 12)); // exactly 50% belongs to the higher detail level
}

TEST(RenderDataCullingTest, RendererLodSettingsRoundTripAndLegacyRecordsDefaultOff){
    auto check = [](auto source){
        std::stringstream stream;
        source.castShadow = false;
        {
            cereal::JSONOutputArchive archive(stream);
            archive(source);
        }
        EXPECT_EQ(stream.str().find("useLods"), std::string::npos);
        decltype(source) loaded;
        loaded.useLods = true;
        {
            cereal::JSONInputArchive archive(stream);
            archive(loaded);
        }
        EXPECT_FALSE(loaded.useLods);
        EXPECT_FALSE(loaded.castShadow);
        EXPECT_TRUE(loaded.lodThresholdsPermille.empty());

        std::stringstream configured;
        source.useLods = true;
        source.lodThresholdsPermille = {600, 201};
        {
            cereal::JSONOutputArchive archive(configured);
            archive(source);
        }
        cereal::JSONInputArchive archive(configured);
        archive(loaded);
        EXPECT_TRUE(loaded.useLods);
        EXPECT_EQ(loaded.lodThresholdsPermille, source.lodThresholdsPermille);
    };
    check(ModelRendererComponent{});
    check(SkinnedModelRendererComponent{});
}

TEST(RenderDataCullingTest, LodInspectorDragsOneBoundaryAndKeepsOtherDefaults){
    struct InspectorRenderer : ModelRendererComponent { using ModelRendererComponent::DrawLodControls; };
    InspectorRenderer renderer;
    auto model = CreateRef<Model>();
    renderer.SetModel(model);
    for(int level: {0, 2, 10}) model->renderTargets.push_back({0, 0, 0, level});
    model->RebuildLodLevels();
    renderer.useLods = true;

    auto* previous = ImGui::GetCurrentContext();
    auto* context = ImGui::CreateContext();
    ImGui::SetCurrentContext(context);
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = {616, 240}; // 600 whole pixels of bar width after window padding
    unsigned char* pixels;
    int w, h;
    io.Fonts->GetTexDataAsRGBA32(&pixels, &w, &h);

    ImVec2 bar, percentField;
    float width;
    auto frame = [&](ImVec2 mouse, bool down){
        io.AddMousePosEvent(mouse.x, mouse.y);
        io.AddMouseButtonEvent(ImGuiMouseButton_Left, down);
        ImGui::NewFrame();
        ImGui::SetNextWindowPos({0, 0});
        ImGui::SetNextWindowSize(io.DisplaySize);
        ImGui::Begin("Inspector");
        bar = ImGui::GetCursorScreenPos();
        bar.y += ImGui::GetFrameHeight() + ImGui::GetStyle().ItemSpacing.y + ImGui::GetFrameHeight() * 0.5f;
        width = ImGui::GetContentRegionAvail().x;
        renderer.DrawLodControls();
        percentField = ImGui::GetItemRectMin();
        percentField.x += 8.0f;
        percentField.y += ImGui::GetFrameHeight() * 0.5f;
        ImGui::End();
        ImGui::Render();
    };
    frame({0, 0}, false);
    frame({bar.x + width * 0.5f, bar.y}, true);
    frame({bar.x + width * 0.6f, bar.y}, true);
    EXPECT_EQ(renderer.lodThresholdsPermille, (std::vector<int>{400, 250}));
    frame({bar.x + width * 0.9f, bar.y}, true);
    EXPECT_EQ(renderer.lodThresholdsPermille, (std::vector<int>{250, 250}));
    frame({bar.x + width * 0.9f, bar.y}, false);
    frame(percentField, true);
    frame(percentField, false);
    io.AddInputCharactersUTF8("37.2");
    frame(percentField, false);
    EXPECT_EQ(renderer.lodThresholdsPermille, (std::vector<int>{372, 250}));
    ImGui::DestroyContext(context);
    ImGui::SetCurrentContext(previous);
}

TEST(AnimationLodTest, ClosestCameraControlsSharedPoseAndLegacyAnimatorsRunEveryFrame){
    Scene scene(true);
    AnimatorSystem system;
    tf::Executor executor(1);
    auto actor = scene.AddEntity();
    auto camera = scene.AddEntity();
    scene.AddComponent<CameraComponent>(camera);
    scene.GetComponent<TransformComponent>(camera).Position({0, 0, 50});
    auto& anim = scene.AddComponent<AnimatorComponent>(actor);
    auto& renderer = scene.AddComponent<SkinnedModelRendererComponent>(actor);
    auto model = CreateRef<Model>();
    Pose pose(1);
    pose.SetParent(0, -1);
    model->skeleton.Set(pose, pose, {"root"});
    renderer.SetModel(model);
    auto tick = [&](){
        system.AnimationUpdate(scene);
        auto& tasks = scene.GetTaskflow();
        executor.run(tasks).wait();
        tasks.clear();
        return anim.HoldingLodPose();
    };
    EXPECT_FALSE(tick());
    EXPECT_FALSE(tick());
    anim.animationLod.enabled = true;
    EXPECT_FALSE(tick());
    EXPECT_TRUE(tick());
    auto close = scene.AddEntity();
    scene.AddComponent<CameraComponent>(close);
    EXPECT_FALSE(tick());
    EXPECT_FALSE(tick());
    scene.GetRegistry().emplace<SelfDisable>(close);
    EXPECT_FALSE(tick());
    EXPECT_TRUE(tick());
    scene.GetRegistry().emplace<SelfDisable>(camera);
    EXPECT_FALSE(tick());
}

TEST(AnimationLodTest, BudgetDefersOldestFirstAndFullRateBypassesQueue){
    Scene scene(true);
    AnimatorSystem system;
    tf::Executor executor(1);
    auto camera = scene.AddEntity();
    scene.AddComponent<CameraComponent>(camera);
    auto model = CreateRef<Model>();
    Pose rest(1);
    rest.SetParent(0, -1);
    model->skeleton.Set(rest, rest, {"root"});
    auto spawn = [&](float distance){
        auto e = scene.AddEntity();
        scene.GetComponent<TransformComponent>(e).Position({0, 0, distance});
        scene.AddComponent<SkinnedModelRendererComponent>(e).SetModel(model);
        scene.AddComponent<AnimatorComponent>(e).animationLod.enabled = true;
        return e;
    };
    auto nearActor = spawn(1);
    auto disabled = spawn(80);
    scene.GetComponent<AnimatorComponent>(disabled).animationLod.enabled = false;
    std::vector<Entity> crowd;
    for(int i = 0; i < 5; ++i) crowd.push_back(spawn(i % 2 ? 20.f : 50.f));
    auto tick = [&](){
        system.AnimationUpdate(scene);
        auto& tasks = scene.GetTaskflow();
        executor.run(tasks).wait();
        tasks.clear();
        for(auto e: {nearActor, disabled})
            EXPECT_FALSE(scene.GetComponent<SkinnedModelRendererComponent>(e).skipSkinnedDataUpdate);
        return system.LastLodStats();
    };
    EXPECT_EQ(system.maxLodUpdatesPerFrame, 0);
    system.maxLodUpdatesPerFrame = 2;
    auto stats = tick();
    EXPECT_EQ(stats.fullRate, 2);
    EXPECT_EQ(stats.updated, 2);
    EXPECT_EQ(stats.deferred, 3);
    std::vector<Entity> waiting;
    for(auto e: crowd){
        auto& anim = scene.GetComponent<AnimatorComponent>(e);
        if(anim.WaitingForLodBudget()){
            EXPECT_TRUE(scene.GetComponent<SkinnedModelRendererComponent>(e).skipSkinnedDataUpdate);
            EXPECT_TRUE(anim.GetLayer(0).controller.WasSkeletonSet());
            waiting.push_back(e);
        }
    }
    ASSERT_EQ(waiting.size(), 3u);
    // Newly due actors cannot overtake the backlog.
    auto newcomer = spawn(50);
    stats = tick();
    EXPECT_EQ(stats.updated, 2);
    EXPECT_EQ(stats.deferred, 2);
    EXPECT_TRUE(scene.GetComponent<AnimatorComponent>(newcomer).WaitingForLodBudget());
    scene.GetComponent<TransformComponent>(newcomer).Position({0, 0, 1});
    system.maxLodUpdatesPerFrame = 1;
    stats = tick();
    EXPECT_EQ(stats.fullRate, 3);
    EXPECT_EQ(stats.updated, 1);
    EXPECT_EQ(stats.deferred, 0);
    for(auto e: waiting) EXPECT_FALSE(scene.GetComponent<AnimatorComponent>(e).WaitingForLodBudget());
    EXPECT_FALSE(scene.GetComponent<AnimatorComponent>(newcomer).HoldingLodPose());
    for(int i = 0; i < 4; ++i) spawn(50);
    EXPECT_EQ(tick().deferred, 3);
    system.maxLodUpdatesPerFrame = 0;
    stats = tick();
    EXPECT_EQ(stats.updated, 3);
    EXPECT_EQ(stats.deferred, 0);
}

TEST(AnimationLodTest, HeldPosesKeepPlaybackFadesAndRootMotionInSync){
    Pose rest(1);
    rest.SetParent(0, -1);
    Skeleton skeleton(rest, rest, {"root"});
    ClipT clip;
    auto& track = clip[0].GetPositionTrack();
    track.Resize(2);
    track[0] = {};
    track[1] = {};
    track[1].time = 1;
    track[1].value[0] = 10;
    track[1].value[2] = 20;
    clip.RecalculateDuration();
    clip.SetHasRootMotion(true);
    ClipT next = clip;
    next.SetLooping(false);
    CrossFadeController full(skeleton), lod(skeleton);
    for(auto* controller: {&full, &lod}){
        controller->rootMotionIndex = 0;
        controller->Play(&clip);
    }
    for(int frame = 0; frame < 140; ++frame){
        constexpr float dt = 1.f / 60;
        if(frame == 72){
            full.FadeTo(&next, 0.1f);
            lod.FadeTo(&next, 0.1f);
        }
        bool sample = frame % 4 == 0 || lod.FinishesClip(dt);
        auto previous = lod.GetCurrentPose().GetLocalTransform(0).Position();
        full.Update(dt);
        lod.Update(dt, sample);
        EXPECT_FLOAT_EQ(full.GetCurrentTime(), lod.GetCurrentTime());
        EXPECT_EQ(full.GetCurrentClip(), lod.GetCurrentClip());
        EXPECT_FLOAT_EQ(full.RootDelta().Position().x, lod.RootDelta().Position().x);
        float expected = sample ? full.GetCurrentPose().GetLocalTransform(0).Position().z : previous.z;
        EXPECT_FLOAT_EQ(expected, lod.GetCurrentPose().GetLocalTransform(0).Position().z);
    }
}

#ifdef TEST_ASSIMP_IMPORT
class ModelLodImportTest : public ::testing::Test {
protected:
    static void SetUpTestSuite(){ CoreModulesInit(); }
    static void TearDownTestSuite(){ CoreModulesShutdown(); }
};

TEST_F(ModelLodImportTest, LodBudgetLimitsFirstUploadsAndKeepsFullRateActors){
    Scene scene(true);
    AnimatorSystem animation;
    animation.maxLodUpdatesPerFrame = 2;
    auto camera = scene.AddEntity();
    scene.AddComponent<CameraComponent>(camera);
    auto model = CreateRef<Model>();
    Pose rest(1);
    rest.SetParent(0, -1);
    model->skeleton.Set(rest, rest, {"root"});
    std::vector<Entity> actors;
    for(int i = 0; i < 6; ++i){
        auto e = scene.AddEntity();
        actors.push_back(e);
        scene.GetComponent<TransformComponent>(e).Position({0, 0, i ? 50.f : 1.f});
        auto& renderer = scene.AddComponent<SkinnedModelRendererComponent>(e);
        renderer.SetModel(model);
        renderer.useSkinnedData = true;
        auto& lod = scene.AddComponent<AnimatorComponent>(e).animationLod;
        lod.enabled = true;
        lod.farFps = 1;
    }
    RenderContext context;
    RendererFeatureContext features;
    for(int count: {3, 5, 6}){
        animation.AnimationUpdate(scene);
        scene.RunAllTaskAndSync();
        auto before = Graphics::GetStats().uniformBufferUpdates;
        context.UpdateRenderData(scene, features);
        EXPECT_LE(Graphics::GetStats().uniformBufferUpdates - before, 3);
        int initialized = 0;
        for(auto e: actors)
            if(scene.GetComponent<SkinnedModelRendererComponent>(e).skinnedData) ++initialized;
        EXPECT_EQ(initialized, count);
        EXPECT_EQ(animation.LastLodStats().fullRate, 1);
    }
}

TEST_F(ModelLodImportTest, SkinnedPaletteUploadsMatricesAndReusesHeldPoses){
    Scene scene(true);
    const Entity actor = scene.AddEntity("Skinned mesh");
    auto& skin = scene.AddComponent<SkinnedMeshRendererComponent>(actor);
    skin.mesh = ResourceManager::Get().Create<Mesh>();
    skin.mesh->vertices = {{0,0,0}, {1,0,0}, {0,1,0}};
    skin.mesh->indices = {0,1,2};
    skin.mesh->influences.resize(3, IVector4(0));
    skin.mesh->weights.resize(3, Vector4(1,0,0,0));
    skin.mesh->Submit();
    auto lit = ResourceManager::Get().LoadByPath<Shader>("Engine/Shaders/Lit.glsl");
    auto depth = ResourceManager::Get().LoadByPath<Shader>("Engine/Shaders/ShadowMap.glsl");
    ASSERT_TRUE(lit && depth && lit->IsComplete() && depth->IsComplete());
    skin.material = ResourceManager::Get().Create<Material>(lit);
    auto shadow = ResourceManager::Get().Create<Material>(depth);
    skin.posePalette = {glm::translate(Matrix4(1), Vector3(1, 2, 3)) *
        glm::rotate(Matrix4(1), 0.6f, glm::normalize(Vector3(1, 2, 3))) *
        glm::scale(Matrix4(1), Vector3(-2.f))};
    skin.useSkinnedData = true;
    skin.skipSkinnedDataUpdate = true;
    RenderContext context;
    RendererFeatureContext features;
    auto uploadBytes = [&]{
        auto before = Graphics::GetStats().uploadSize;
        context.UpdateRenderData(scene, features);
        return Graphics::GetStats().uploadSize - before;
    };
    EXPECT_EQ(uploadBytes(), sizeof(Matrix4));
    ASSERT_TRUE(skin.skinnedData);
    const auto firstBuffer = skin.skinnedData;
    EXPECT_EQ(uploadBytes(), 0u);
    scene.AddComponent<GpuDrivenRendererComponent>(actor);
    EXPECT_EQ(uploadBytes(), 0u);
    GpuDrivenRenderer gpu;
    CameraRenderPass pass{};
    auto verifyOwnership = [&]{
        gpu.UpdateSources(context);
        gpu.Prepare(pass, shadow);
        context.ForEachGpuCandidate([&](const RenderData& data){
            EXPECT_TRUE(gpu.OwnsOpaqueDraw(data));
            EXPECT_TRUE(gpu.OwnsShadowDraw(data));
        });
    };
    verifyOwnership();
    unsigned candidates = 0;
    context.ForEachGpuCandidate([&](const RenderData& data){
        ++candidates;
        EXPECT_EQ(data.skinnedBuffer, firstBuffer->GetId());
        EXPECT_TRUE(data.HasFlag(RenderData::FromSkinnedMesh));
    });
    EXPECT_EQ(candidates, 1u);
    skin.skipSkinnedDataUpdate = false;
    skin.posePalette[0] = glm::scale(Matrix4(1), Vector3(1, 2, 1));
    EXPECT_EQ(uploadBytes(), 0u); // Tagged updates are staged for the shared bone buffer.
    EXPECT_EQ(skin.skinnedData, firstBuffer);
    verifyOwnership();
    skin.skipSkinnedDataUpdate = true;
    EXPECT_EQ(uploadBytes(), 0u);
}

#if defined(_WIN32) && defined(OpenGL46) && !defined(TestNewGPU_API)
TEST_F(ModelLodImportTest, BatchesIndependentSkinnedPosesInCameraAndShadowDraws){
    Scene scene(true);
    auto mesh = ResourceManager::Get().Create<Mesh>();
    mesh->vertices = {{-.18f,-.25f,.4f}, {.18f,-.25f,.4f}, {0,.25f,.4f}};
    mesh->indices = {0,1,2};
    mesh->influences.resize(3, IVector4(0));
    mesh->weights.resize(3, Vector4(1,0,0,0));
    mesh->Submit();
    auto color = ResourceManager::Get().LoadByPath<Shader>("Engine/Shaders/Unlit.glsl");
    auto depth = ResourceManager::Get().LoadByPath<Shader>("Engine/Shaders/ShadowMap.glsl");
    ASSERT_TRUE(color && depth && color->IsComplete() && depth->IsComplete());
    auto material = ResourceManager::Get().Create<Material>(color);
    auto shadow = ResourceManager::Get().Create<Material>(depth);
    auto actor = [&](float x){
        auto e = scene.AddEntity("Character");
        auto& skin = scene.AddComponent<SkinnedMeshRendererComponent>(e);
        skin.mesh = mesh;
        skin.material = material;
        skin.posePalette = {glm::translate(Matrix4(1), Vector3(x,0,0))};
        skin.skipSkinnedDataUpdate = true;
        scene.AddComponent<GpuDrivenRendererComponent>(e);
        return e;
    };
    actor(-.5f);
    auto right = actor(.5f);
    RenderContext context;
    RendererFeatureContext features;
    GpuDrivenRenderer gpu;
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

    unsigned previousX, previousY, previousWidth, previousHeight;
    Graphics::GetViewport(&previousX, &previousY, &previousWidth, &previousHeight);
    Graphics::SetViewport(0, 0, 64, 32);
    auto verify = [&](int draws, int rightPixel){
        auto beforeUniforms = Graphics::GetStats().uniformBufferUpdates;
        context.UpdateRenderData(scene, features);
        EXPECT_EQ(Graphics::GetStats().uniformBufferUpdates, beforeUniforms);
        gpu.UpdateSources(context);
        gpu.Prepare(pass, shadow);
        for(bool shadows: {false, true}){
            Graphics::BeginFramebuffer(target);
            auto before = Graphics::GetStats().drawCalls;
            if(shadows) gpu.DrawShadows(pass.camera.frustum);
            else gpu.Draw();
            EXPECT_EQ(Graphics::GetStats().drawCalls - before, draws);
            std::array<float, 64> depthRow{};
            read(0, 16, 64, 1, GL_DEPTH_COMPONENT, GL_FLOAT, depthRow.data());
            Graphics::EndFramebuffer();
            EXPECT_LT(depthRow[16], .99f);
            EXPECT_LT(depthRow[rightPixel], .99f);
            EXPECT_GT(depthRow[32], .99f);
            if(rightPixel != 48) EXPECT_GT(depthRow[48], .99f);
        }
    };
    verify(1, 48);
    auto& rightSkin = scene.GetComponent<SkinnedMeshRendererComponent>(right);
    rightSkin.skipSkinnedDataUpdate = false;
    rightSkin.posePalette[0] = glm::translate(Matrix4(1), Vector3(.75f,0,0));
    verify(1, 56); // Only the right palette changed.
    // A direct-only pass can still consume the latest tagged pose via its UBO.
    Graphics::BeginFramebuffer(target);
    material->SetPass(material->MainPass());
    auto beforeBind = Graphics::GetStats().uniformBufferUpdates;
    for(int i = 0; i < 2; ++i){
        Graphics::DrawMeshSkinned(*mesh, *material, Matrix4(1), rightSkin.skinnedData.get(), 1);
    }
    EXPECT_EQ(Graphics::GetStats().uniformBufferUpdates - beforeBind, 1);
    float directDepth = 1.f;
    read(56, 16, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, &directDepth);
    EXPECT_LT(directDepth, .99f);
    Graphics::EndFramebuffer();
    Graphics::SetViewport(previousX, previousY, previousWidth, previousHeight);
}
#endif

TEST_F(ModelLodImportTest, LoadsNamedAndSharedTargetsFromSourceAndModelbin){
    const auto folder = std::filesystem::temp_directory_path() /
        ("OneDudeLod-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    ASSERT_TRUE(std::filesystem::create_directory(folder));
    const auto obj = folder / "tree.obj";
    const auto binary = folder / "tree.modelbin";
    {
        std::ofstream out(obj);
        out << "v 0 0 0\nv 1 0 0\nv 0 1 0\n"
               "o Tree_LOD2\nf 1 2 3\no Tree_LOD0\nf 1 2 3\no Ornament\nf 1 2 3\n";
    }
    Model model;
    ASSERT_TRUE(model.LoadFromFile(obj.string()));
    ASSERT_EQ(model.GetLodLevels(), (std::vector<int>{0, 2}));
    ASSERT_EQ(model.renderTargets.size(), 3u);
    ASSERT_TRUE(model.Save(binary.string(), Resource::SaveType::FinalBinary));
    Model packed;
    ASSERT_TRUE(packed.LoadFromFile(binary.string()));
    EXPECT_EQ(packed.GetLodLevels(), model.GetLodLevels());
    ASSERT_EQ(packed.renderTargets.size(), model.renderTargets.size());
    for(size_t i = 0; i < model.renderTargets.size(); ++i){
        EXPECT_EQ(packed.renderTargets[i].lodLevel, model.renderTargets[i].lodLevel);
    }
    // Drop the optional trailer to exercise the legacy node-name fallback.
    std::filesystem::resize_file(binary, std::filesystem::file_size(binary) -
        sizeof(uint32_t) - model.renderTargets.size() * sizeof(int));
    Model legacy;
    ASSERT_TRUE(legacy.LoadFromFile(binary.string()));
    EXPECT_EQ(legacy.GetLodLevels(), model.GetLodLevels());

    const auto prefab = (folder / "tree.prefab").generic_string();
    const auto scenePath = (folder / "trees.scene").generic_string();
    auto asset = ResourceManager::Get().LoadByPath<Model>(obj.generic_string());
    ASSERT_TRUE(asset);
    Scene scene(true);
    Entity tree = scene.AddEntity("Tree");
    auto& renderer = scene.AddComponent<ModelRendererComponent>(tree);
    renderer.SetModel(asset);
    ASSERT_TRUE(scene.Save(scenePath.c_str(), EntityNull)); // old renderer layout
    renderer.useLods = true;
    renderer.lodThresholdsPermille = {372};
    ASSERT_TRUE(scene.Save(prefab.c_str(), tree));
    Scene restored(true);
    restored.Load(scenePath.c_str());
    auto original = restored.FindEntityByName("Tree");
    ASSERT_TRUE(restored.IsValid(original));
    ASSERT_TRUE(restored.HasComponent<ModelRendererComponent>(original));
    EXPECT_FALSE(restored.GetComponent<ModelRendererComponent>(original).useLods);
    auto instance = restored.InstantiatePrefab(prefab.c_str());
    ASSERT_TRUE(restored.IsValid(instance));
    ASSERT_TRUE(restored.HasComponent<ModelRendererComponent>(instance));
    const auto& imported = restored.GetComponent<ModelRendererComponent>(instance);
    EXPECT_EQ(imported.GetModel(), asset);
    EXPECT_TRUE(imported.useLods);
    EXPECT_EQ(imported.lodThresholdsPermille, (std::vector<int>{372}));

    auto& environment = scene.AddComponent<EnvironmentComponent>(scene.AddEntity("Environment"));
    auto actor = scene.AddEntity("Actor");
    scene.AddComponent<SkinnedModelRendererComponent>(actor).SetModel(asset);
    auto& animator = scene.AddComponent<AnimatorComponent>(actor);
    animator.animationLod.enabled = true;
    animator.animationLod.farFps = 1;
    auto camera = scene.AddEntity("Camera");
    scene.AddComponent<CameraComponent>(camera);
    scene.GetComponent<TransformComponent>(camera).Position({0, 0, 50});
    RenderContext context;
    RendererFeatureContext features;
    AnimatorSystem animation;
    for(int bias: {100, 1000}){
        environment.settings.lodBiasPercent = bias;
        context.UpdateRenderData(scene, features, environment.settings.lodBiasPercent);
        float finestThreshold = 0;
        context.RenderDataLoopNew([&](RenderData& data){
            if(data.entityId == static_cast<uint32_t>(tree))
                finestThreshold = std::max(finestThreshold, data.lodRange.x);
        });
        EXPECT_NEAR(finestThreshold, 0.372f * 100.f / bias, 1e-5f);
        animation.AnimationUpdate(scene);
        scene.RunAllTaskAndSync();
        EXPECT_EQ(animator.HoldingLodPose(), bias == 1000);
    }
    auto& skin = scene.GetComponent<SkinnedModelRendererComponent>(actor);
    skin.useSkinnedData = true;
    auto uploadCount = [&](){
        int before = Graphics::GetStats().uniformBufferUpdates;
        context.UpdateRenderData(scene, features);
        return Graphics::GetStats().uniformBufferUpdates - before;
    };
    EXPECT_EQ(uploadCount(), 1); // Initialize the buffer even on a held frame.
    EXPECT_EQ(uploadCount(), 0);
    scene.GetComponent<TransformComponent>(camera).Position({0, 0, 0});
    animation.AnimationUpdate(scene);
    scene.RunAllTaskAndSync();
    EXPECT_EQ(uploadCount(), 1);
    std::filesystem::remove(scenePath);
    std::filesystem::remove(prefab);
    std::filesystem::remove(obj);
    std::filesystem::remove(obj.string() + ".meta");
    std::filesystem::remove(binary);
    std::filesystem::remove(folder);
}
#endif

} // namespace
} // namespace OD
