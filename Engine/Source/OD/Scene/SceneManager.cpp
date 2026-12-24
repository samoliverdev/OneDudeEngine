#include "OD/pch.h"
#include "SceneManager.h"
#include "OD/Scene/SceneManagerRegistration.h"
#include "Prefab.h"
#include "EntityHandle.h"
#include "OD/Core/Application.h"
#include "OD/Core/Lua.h"
#include "OD/Core/Instrumentor.h"
#include "OD/Core/GlobalSettings.h"
#include "OD/Serialization/CerealImGui.h"

namespace OD{

extern void SceneModuleInit();

void SceneManagerModuleInit(){
    Application::AddModule(&SceneManager::Get());

    LuaBindsDB::Get().RegisterLuaBind<TransformComponent>();
    LuaBindsDB::Get().RegisterLuaBind<InfoComponent>();
    LuaBindsDB::Get().RegisterLuaBind<EntityHandle>();
    LuaBindsDB::Get().RegisterLuaBind<Scene>();
    
    SceneManager::Get().RegisterComponent<SelfDisable>("SelfDisable");
    SceneManager::Get().RegisterComponent<SkipDraw>("SkipDraw");
    SceneManager::Get().RegisterComponent<DontSave>("DontSave");
    SceneManager::Get().RegisterComponent<HideInEditor>("HideInEditor");

    ResourceTypesDB::Get().RegisterAssetType<Prefab>(".prefab", 
        [](const std::string& path) -> Ref<Resource>{ return ResourceManager::Get().LoadByPath<Prefab>(path); }
    );

    GlobalSettings::Get().Register<GlobalSceneData>("Layers");

    SceneModuleInit();
}

SceneManager& SceneManager::Get(){
    static SceneManager sceneManager;
    return sceneManager;
}

void SceneManager::OnInit(){}

void SceneManager::OnExit(){
    tempScene = nullptr; 

    if(activeScene != nullptr){
        //delete activeScene;
        if(activeScene != nullptr) activeScene->Stop();
        activeScene = nullptr;
    }

    for(auto& i : globalSystems){
        delete i.second;
    };
    globalSystems.clear();

    coreComponentsSerializer.clear();
    componentsSerializer.clear();
    scriptsSerializer.clear();
    addSystemFuncs.clear();
}

void SceneManager::OnUpdate(float deltaTime){
    OD_PROFILE_SCOPE("SceneManager::OnUpdate");

    if(toLoad.empty() == false){
        Ref<Scene> scene = CreateRef<Scene>();
        if(activeScene != nullptr) activeScene->Stop();
        activeScene = scene;
        scene->Load(toLoad.c_str());
        scene->Start();

        toLoad = "";
        tempScene = nullptr;
        toLoadTempScene = false;
        isLoading = false;
        tempScene = nullptr;
    }

    //Info: Temp, remove this later
    if(toLoadTempScene){
        if(tempSceneIsSave){
            tempScene = activeScene;
            if(activeScene != nullptr) activeScene->Stop();
            activeScene = CreateRef<Scene>(*tempScene);
            activeScene->Start();

            toLoad = "";
            isLoading = false;
            toLoadTempScene = false;
        } else {
            if(activeScene != nullptr) activeScene->Stop();
            activeScene = tempScene;
            activeScene->Start();

            toLoad = "";
            isLoading = false;
            toLoadTempScene = false;
            tempScene = nullptr;
        }
    }

    //if(isLoading) return;

    if(GetActiveScene() == nullptr) return;
    GetActiveScene()->Update();
}

void SceneManager::OnRender(float deltaTime){
    OD_PROFILE_SCOPE("SceneManager::OnRender");

    if(GetActiveScene() == nullptr) return;
    GetActiveScene()->Draw();
}

void SceneManager::OnGUI(){}
void SceneManager::OnResize(int width, int height){}

//Info: Temp, remove this later
void SceneManager::_LoadTempClonedScene(bool isSave){
    toLoadTempScene = true;
    tempSceneIsSave = isSave;
    isLoading = true;
}

bool SceneManager::_HasTempScene(){
    return tempScene != nullptr;
}

void SceneManager::LoadScene(const std::string& path){ 
    toLoad = path; 
    isLoading = true;
}

bool SceneManager::IsLoading(){ 
    return isLoading; 
}

SceneManager::SceneState SceneManager::GetSceneState(){ 
    return sceneState; 
}

bool SceneManager::InEditor(){ 
    return inEditor; 
}

Ref<Scene> SceneManager::GetActiveScene(){ 
    //if(activeScene == nullptr) return NewScene();
    return activeScene; 
}

void SceneManager::SetActiveScene(Ref<Scene> s){ 
    if(activeScene != nullptr) activeScene->Stop();
    activeScene = s; 
}

Ref<Scene> SceneManager::NewScene(){
    //if(activeScene != nullptr) delete activeScene;

    if(activeScene != nullptr) activeScene->Stop();
    activeScene = CreateRef<Scene>();// new Scene();

    return activeScene;
}

void SceneManager::DestroyActiveScene(){
    //delete activeScene;
    if(activeScene != nullptr) activeScene->Stop();
    activeScene = nullptr;
}

}
