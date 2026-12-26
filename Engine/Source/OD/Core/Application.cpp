#include "OD/pch.h"
#include "Application.h"
#include "Module.h"
#include "Project.h"
#include "ImGui.h"
#include "Input.h"
#include "Time.h"
#include "Log.h"
#include "LiveCommands.h"
#include "Instrumentor.h"
#include "Lua.h"
#include "PhysFSPackage.h"
#include "OD/Core/ResourceManager.h"
#include "OD/Core/GlobalSettings.h"
#include "OD/Core/MemoryTracker.h"
#include "OD/Platform/Platform.h"
#include "OD/Graphics/Graphics.h"
#include "OD/Graphics/GraphicsDevice.h"
#include "OD/CoreModulesStartup.h"
#include "OD/Serialization/SerializationExtra.h"

#include "OD/Gfx/Gfx.h"

#include "OD/Graphics/Texture.h"

namespace OD{

extern Gfx::Device* gfxDevice;

std::vector<std::string> args;
static bool liveCommandsRequested = false;
std::vector<Module*> modules;
std::vector<Module*> modulesToAdd;
std::vector<Module*> modulesToRemove;
bool appHasInited = false;
bool inUpdate = false;

Action<void()> onFrameEnd;

ApplicationCallbacks callbacks;

Gfx::Device* gpuDevice = nullptr;

//Module* mainModule;
bool running = true;
static int exitCode = 0;
int width;
int heigth;

float deltaTime = 0.0f;	// Time between current frame and last frame
float lastFrame = 0.0f; 

extern GraphicsDevice* graphicsDevice;

bool hasLoadGlobalSetting = false;

const std::vector<Module*> Application::Modules(){
    return modules;
}

//INFO: Maybe register a Shutdown callback and maybe a init call back too
bool Application::Create(Module* inMainModule, ApplicationConfig appConfig, const char* projectPath, ApplicationCallbacks incallbacks, Ref<Project> customProj){
    Log::Init();

    LogInfo("Engine Texture2D TypeId: %llu", static_cast<unsigned long long>(GetType<Texture2D>()));
    //LogInfo("Engine ApplicationConfig EnttTypeId: %u", entt::type_id<ApplicationConfig>().index());
    //LogInfo("Engine Texture2D EnttTypeId: %u", entt::type_id<Texture2D>().index());

    Ref<Project> project = nullptr;

    if(customProj != nullptr){
        project = ProjectManager::LoadProject(projectPath, customProj);
    } else {
        project = ProjectManager::LoadProject(projectPath);
    }

    if(project == nullptr){
        Log::Shutdown();
        return false;
    }

    callbacks = incallbacks;

    /*auto exists = [](const char *fname){
        FILE *file;
        if((file = fopen(fname, "r"))){
            fclose(file);
            return 1;
        }
        return 0;
    };
    auto FileExists = [](const std::string& name){
        std::ifstream f(name);
        return f.good();
    };
    LogInfo("File exist: %s %d", "Engine/Fonts/fa-solid-900.ttf", exists("Engine/Fonts/fa-solid-900.ttf"));*/

    width = appConfig.startWidth;
    heigth = appConfig.startHeight;

    if(!Graphics::SelectGraphicsDevice(appConfig.graphicsDeviceName)){
        Log::Shutdown();
        return false;
    }

    if(Platform::SystemStartup(appConfig) == false) return false;

    ////////////////////////////////
    #ifdef TestNewGPU_API
    gpuDevice = dynamic_cast<Gfx::Device*>(Graphics::GetGraphicsDevice());
    gpuDevice->Init(appConfig.renderingMode);
    #endif
    ////////////////////////////////

    Graphics::Initialize();

    
    //Input::_Initialize(0, 0);
    #ifdef __EMSCRIPTEN__
    #else
    //JobSystem::Initialize();
    #endif
    //AssetTypesDB::_Init();
    //CoreModulesStartup();
    
    //mainModule = inMainModule;
    AddModule(inMainModule); //mainModule);

    /*for(auto i: modules){
        i->OnInit();
    }*/

    running = true;
    appHasInited = true;

    PhysFS::Init();

    auto PathExists = [](const std::string& path){
        return std::filesystem::exists(path);
    };

    //OD::AssetManager::Get().StartHotReload();
    if(project->defaultPackagePath.empty() == false && PathExists(project->defaultPackagePath) &&
       PhysFS::Mount(project->defaultPackagePath.c_str())){
        ResourceManager::Get().Mount(PhysFS::GetPackage());
    }

    if(callbacks.onInit != nullptr) callbacks.onInit();
    LiveCommands::Start(liveCommandsRequested);

    //MemoryTracker::SetAllocationBreakpointSize(1024*1024);
    //MemoryTracker::SetAllocationBreakpointSize(0);

    return true;
}

//#include "OD/Platform/OpenGL/GL.h"
//#include <GLFW/glfw3.h>

void Application::DrawImGui(){
    #ifdef TestNewGPU_API
    if(gfxDevice == nullptr || gfxDevice->ImGuiSupported() == false) return;
    #else
    if(graphicsDevice->ImGuiSupport() == false) return;
    #endif

    OD_PROFILE_SCOPE("Application::Run::OnGUI");
    Platform::ImguiBegin();
    for(auto i: modules) i->OnGUI();
    Platform::ImguiEnd();
}

void Application::DrawImGui(std::function<void()> func){
    #ifdef TestNewGPU_API
    if(gfxDevice == nullptr || gfxDevice->ImGuiSupported() == false) return;
    #else
    if(graphicsDevice->ImGuiSupport() == false) return;
    #endif

    OD_PROFILE_SCOPE("Application::Run::OnGUI");
    Platform::ImguiBegin();
    func();
    Platform::ImguiEnd();
}

void Application::Loop(){
    MemoryTracker::BeginFrame();
    Graphics::GetStats().uploadSize = 0;
    if(hasLoadGlobalSetting == false){
        hasLoadGlobalSetting = true;
        GlobalSettings::Get().Load("../GlobalSettings");
    }

    /*#if OD_PROFILE
    Instrumentor::BeginLoop();
    #endif*/

    {
    OD_PROFILE_SCOPE("Application::Loop");

    float currentFrame = Platform::GetTime();
    deltaTime = currentFrame - lastFrame;
    lastFrame = currentFrame; 

    Time::UnscaledDeltaTime(deltaTime);
    Time::Update(deltaTime);

    Platform::PumpMessages();
    //Platform::PreUpdate();
    //Graphics::_Begin();
    Input::Update();

    OD::ResourceManager::Get().ApplyHotReload();

    for(auto i: modulesToAdd) _AddModule(i);
    modulesToAdd.clear();

    inUpdate = true;
    LiveCommands::Poll();
    {
        OD_PROFILE_SCOPE("Application::Run::OnUpdate");
        for(auto i: modules) i->OnUpdate(deltaTime);
    }

    //Platform::SwapBuffers();
    Platform::PreUpdate();
    Graphics::_Begin();
    {
        OD_PROFILE_SCOPE("Application::Run::OnRender");
        for(auto i: modules) i->OnRender(deltaTime);
    }
    DrawImGui();
    /*Platform::ImguiBegin();
    {
        if(graphicsDevice->ImGuiSupport()){
            OD_PROFILE_SCOPE("Application::Run::OnGUI");
            for(auto i: modules) i->OnGUI();
        }
        //#endif
    }
    Platform::ImguiEnd();*/
    inUpdate = false;

    {
    OD_PROFILE_SCOPE("Application::Run::3");
    for(auto i: modulesToRemove) _RemoveModule(i);
    modulesToRemove.clear();
    onFrameEnd.Invoke();
    }

    Input::PostUpdate();
    Graphics::_End();
    Platform::LateUpdate();

    #ifndef TestNewGPU_API
    Platform::PollEvents();
    Platform::SwapBuffers();
    #endif
    }

    const MemoryTracker::FrameStats allocationStats = MemoryTracker::EndFrame();
    if(allocationStats.allocationCount != 0){
        const double allocatedBytes = static_cast<double>(allocationStats.allocatedBytes);
        if(allocationStats.allocatedBytes >= 1024ull * 1024ull){
            LogInfo("Memory allocations this frame: %llu calls, %.2f MiB", static_cast<unsigned long long>(allocationStats.allocationCount), allocatedBytes / (1024.0 * 1024.0));
        } else if(allocationStats.allocatedBytes >= 1024ull){
            LogInfo("Memory allocations this frame: %llu calls, %.2f KiB", static_cast<unsigned long long>(allocationStats.allocationCount), allocatedBytes / 1024.0);
        } else {
            LogInfo("Memory allocations this frame: %llu calls, %llu bytes", static_cast<unsigned long long>(allocationStats.allocationCount), static_cast<unsigned long long>(allocationStats.allocatedBytes));
        }
    }

    /*#if OD_PROFILE
    Instrumentor::EndLoop();
    #endif*/
}

bool Application::Run(){
    /*while(running){
        #if OD_PROFILE
        Instrumentor::BeginLoop();
        #endif

        {
        OD_PROFILE_SCOPE("Application::Run");

        float currentFrame = Platform::GetTime();
        deltaTime = currentFrame - lastFrame;
        lastFrame = currentFrame; 

        Platform::PumpMessages();
        //Platform::PreUpdate();
        //Graphics::_Begin();
        Input::Update();

        for(auto i: modulesToAdd) _AddModule(i);
        modulesToAdd.clear();

        inUpdate = true;
        {
            OD_PROFILE_SCOPE("Application::Run::OnUpdate");
            for(auto i: modules) i->OnUpdate(deltaTime);
        }
        //Platform::SwapBuffers();
        Platform::PreUpdate();
        Graphics::_Begin();
        {
            OD_PROFILE_SCOPE("Application::Run::OnRender");
            for(auto i: modules) i->OnRender(deltaTime);
        }
        {
            OD_PROFILE_SCOPE("Application::Run::OnGUI");
            for(auto i: modules) i->OnGUI();
        }
        inUpdate = false;

        {
        OD_PROFILE_SCOPE("Application::Run::3");
        for(auto i: modulesToRemove) _RemoveModule(i);
        modulesToRemove.clear();
        onFrameEnd.Invoke();
        }

        Graphics::_End();
        Platform::LateUpdate();
        Platform::SwapBuffers();
        }

        #if OD_PROFILE
        Instrumentor::EndLoop();
        #endif
    }*/

#ifdef __EMSCRIPTEN__
    LogInfo("EMSCRIPTEN Loop");
    emscripten_set_main_loop(Loop, 0, true);
#else
    while(running){
        #if OD_PROFILE
        Instrumentor::BeginLoop();
        #endif

        #ifdef TestNewGPU_API
        
        gpuDevice->StartRender();
        {
            //SimpleTimer s([](float t){ LogInfo("CpuTime: %g", t); });
            Loop();
            Platform::PollEvents();
        }
        {
        OD_PROFILE_SCOPE("Application::UpdateRender");
        gpuDevice->UpdateRender();
        }
        #else
        Loop();
        #endif

        #if OD_PROFILE
        Instrumentor::EndLoop();
        #endif
    }
#endif

    OnExit();

    return true;
}

void Application::OnExit(){
    LiveCommands::Stop();
    ///////////////////////////
    #ifdef TestNewGPU_API
    gpuDevice->Shut();
    #endif
    /////////////////

    if(callbacks.onShutdown != nullptr) callbacks.onShutdown();

    GlobalSettings::Get().Save("../GlobalSettings");

    //LogInfo("Application::OnExit");

    //OD::AssetManager::Get().StopHotReload();

    /*for(auto i: modules){
        i->OnExit();
        if(i->DeleteOnExit()) delete i;
    }*/
    //OnExit by reverse orde
    for(auto it = modules.rbegin(); it != modules.rend(); ++it){
        auto i = *it;
        i->OnExit();
        if(i->DeleteOnExit()) delete i;
    }
    modules.clear();

    onFrameEnd.Clean();

    ResourceTypesDB::Get().assetFuncs.clear();
    ResourceManager::Get().UnloadAll();
    //AssetTypesDB::Get().assetFuncs.clear();

    PhysFS::Shutdown();

    Graphics::Shutdown();
    //Input::_Shutdown(0);
    Platform::SystemShutdown(0);
    Log::Shutdown();
}

void Application::SetExitCode(int code){ exitCode = code; }
int Application::GetExitCode(){ return exitCode; }

void Application::Quit(){
    running = false;
}

void Application::Exit(){
    OnExit();
    exit(exitCode);
}

void Application::GetFramebufferSize(int* width, int* height){}

float Application::DeltaTime(){ return deltaTime * Time::TimeScale(); }
int Application::ScreenWidth(){ return width; }
int Application::ScreenHeight(){ return heigth; }

void Application::Vsync(bool enabled){ Platform::SetVSync(enabled); }
bool Application::Vsync(){ return Platform::IsVSync(); }

void Application::_OnResize(int inWidth, int inHeight){
    width = inWidth;
    heigth = inHeight;

    if(width == 0 || heigth == 0)return; // skip

    //mainModule->OnResize(_width, _height);
    for(auto i: modules) i->OnResize(width, heigth);
}

Action<void()>& Application::GetOnFrameEnd(){
    return onFrameEnd;
}

void Application::RemoveModule(Module* module){
    if(inUpdate == false){
        _RemoveModule(module);
        return;
    }

    if(std::find(modules.begin(), modules.end(), module) == modules.end()){
        LogError("Trying remove module with has not added");
        return;
    }

    modulesToRemove.push_back(module);
}

void Application::AddModule(Module* module){
    if(inUpdate == true || appHasInited == false){
        modulesToAdd.push_back(module);
        return;
    }
    _AddModule(module); 
}

void Application::_RemoveModule(Module* module){
    if(std::find(modules.begin(), modules.end(), module) == modules.end()){
        LogError("Trying remove module with has not added");
        return;
    }

    modules.erase(std::remove(modules.begin(), modules.end(), module), modules.end());
    module->OnExit();
    LiveCommands::Unregister(*module);
}

void Application::_AddModule(Module* module){
    modules.push_back(module);
    modules.back()->OnInit();

    //auto SortFunc = [](Module* a, Module* b){ return a->ExecutionSortPriority() < b->ExecutionSortPriority(); };
    //std::stable_sort(modules.begin(), modules.end(), SortFunc);
}

const std::vector<Module*>& Application::GetAllModules(){
    return modules;
}

void Application::SetArgs(int argc, char* const* argv){
    args.clear();
    liveCommandsRequested = false;
    for(int i = 0; i < argc; ++i){
        if(i > 0 && std::string_view(argv[i]) == "--live-commands"){
            liveCommandsRequested = true;
        } else {
            args.emplace_back(argv[i]);
        }
    }
}

std::vector<std::string>& Application::GetArgs(){
    return args;
}

void Application::CreateLuaBind(sol::state& lua){
    lua.new_usertype<Application>(
        "Application",
        "ScreenWidth", Application::ScreenWidth,
        "ScreenHeight", Application::ScreenHeight,
        "DeltaTime", Application::DeltaTime,
        "Quit", Application::Quit,
        "Exit", Application::Exit,
        "Vsync", sol::overload(
            [](){ return Application::Vsync(); },
            [](bool v){ Application::Vsync(v); }
        )
    );
}

}
