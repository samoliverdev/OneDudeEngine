#include <gtest/gtest.h>
#include "OD/Core/Log.h"
#include "OD/Core/ResourceManager.h"
#include "OD/Scene/Prefab.h"
#include <filesystem>

namespace OD{

TEST(PrefabHotReload, SavingRefreshesCachedAssetAndExistingInstance){
    struct TestResources{
        std::shared_ptr<spdlog::logger> logger = Log::GetLogger();
        std::filesystem::path path = std::filesystem::temp_directory_path() / "OneDudePrefabHotReload.prefab";
        ~TestResources(){
            Log::GetLogger() = logger;
            std::error_code error;
            std::filesystem::remove(path, error);
        }
    } resources;
    if(!Log::GetLogger()) Log::GetLogger() = std::make_shared<spdlog::logger>("PrefabHotReload");

    auto path = resources.path.generic_string();
    Scene scene(true);
    Entity source = scene.AddEntity("Original");
    Entity originalChild = scene.AddEntity("Old child");
    scene.SetParent(source, originalChild);
    ASSERT_TRUE(scene.Save(path.c_str(), source));

    auto cached = ResourceManager::Get().LoadByPath<Prefab>(resources.path.string());
    ASSERT_NE(cached, nullptr);
    Entity instance = scene.InstantiatePrefab(*cached);
    Entity parent = scene.AddEntity("Instance parent");
    scene.SetParent(parent, instance);
    scene.GetComponent<TransformComponent>(instance).LocalPosition(Vector3(3, 4, 5));

    scene.GetComponent<InfoComponent>(source).name = "Revised";
    scene.DestroyEntityImmediate(originalChild);
    Entity revisedChild = scene.AddEntity("New child");
    scene.SetParent(source, revisedChild);

    ASSERT_TRUE(scene.Save(path.c_str(), source));
    ASSERT_TRUE(scene.IsValid(instance));
    EXPECT_EQ(scene.GetComponent<InfoComponent>(instance).name, "Revised");
    auto& transform = scene.GetComponent<TransformComponent>(instance);
    EXPECT_EQ(transform.Parent(), parent);
    EXPECT_EQ(transform.LocalPosition(), Vector3(3, 4, 5));
    EXPECT_EQ(transform.Children().size(), 1u);
    EXPECT_TRUE(scene.IsValid(scene.FindEntityByNameInChildren(instance, "New child")));
    EXPECT_EQ(cached->GetComponentInRoot<InfoComponent>().name, "Revised");
    EXPECT_TRUE(scene.IsValid(revisedChild));
}

TEST(PrefabHotReload, EditingASeparateHierarchyPreservesNestedPrefabLinks){
    struct TestResources{
        std::shared_ptr<spdlog::logger> logger = Log::GetLogger();
        std::filesystem::path folder = std::filesystem::temp_directory_path() / "OneDudePrefabEditMode";
        ~TestResources(){
            Log::GetLogger() = logger;
            std::error_code error;
            std::filesystem::remove(folder / "Nested.prefab", error);
            std::filesystem::remove(folder / "Outer.prefab", error);
            std::filesystem::remove(folder, error);
        }
    } resources;
    if(!Log::GetLogger()) Log::GetLogger() = std::make_shared<spdlog::logger>("PrefabEditMode");
    std::filesystem::create_directories(resources.folder);
    auto nestedPath = (resources.folder / "Nested.prefab").generic_string();
    auto outerPath = (resources.folder / "Outer.prefab").generic_string();

    Scene original(true);
    Entity outer = original.AddEntity("Outer");
    Entity nested = original.AddEntity("Nested");
    Entity nestedChild = original.AddEntity("Nested child");
    original.SetParent(nested, nestedChild);
    ASSERT_TRUE(original.Save(nestedPath.c_str(), nested));
    original.SetParent(outer, nested);
    ASSERT_TRUE(original.Save(outerPath.c_str(), outer));

    Scene stage(true);
    Entity stageRoot = stage.InstantiatePrefab(outerPath.c_str());
    ASSERT_TRUE(stage.IsValid(stageRoot));
    stage.UnpackPrefab(stageRoot);
    Entity stageNested = stage.FindEntityByNameInChildren(stageRoot, "Nested");
    ASSERT_TRUE(stage.IsValid(stageNested));
    Entity stageNestedChild = stage.FindEntityByNameInChildren(stageNested, "Nested child");
    ASSERT_TRUE(stage.IsValid(stageNestedChild));
    EXPECT_EQ(stage.GetComponent<InfoComponent>(stageNested).Type(), EntityType::PrefabRoot);
    EXPECT_EQ(stage.GetComponent<InfoComponent>(stageNestedChild).Type(), EntityType::PrefabChild);
    EXPECT_EQ(stage.GetComponent<InfoComponent>(stageRoot).Type(), EntityType::Stand);
    stage.GetComponent<InfoComponent>(stageRoot).name = "Edited outer";
    EXPECT_EQ(original.GetComponent<InfoComponent>(outer).name, "Outer");

    ASSERT_TRUE(stage.Save(outerPath.c_str(), stageRoot));
    ASSERT_TRUE(original.RefreshPrefab(outerPath));
    stage.UnpackPrefab(stageRoot);
    EXPECT_EQ(original.GetComponent<InfoComponent>(outer).name, "Edited outer");
    EXPECT_EQ(stage.GetComponent<InfoComponent>(stageRoot).Type(), EntityType::Stand);
    EXPECT_EQ(stage.GetComponent<InfoComponent>(stageNested).PrefabPath(), nestedPath);
}

}
