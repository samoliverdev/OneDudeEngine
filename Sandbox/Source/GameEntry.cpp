//#define RESOURCES_PATH "C:/Users/sam/Desktop/BuildTest/"

#include "OD/pch.h"
#include <OD/Entry.h>
#include "Samples/BaseMesh.h"
#include "Samples/LoadModel.h"
#include "Samples/Light.h"
#include "Samples/ECS.h"
//#include "Framebuffer_5.h"
#include "Samples/Physics.h"
//#include "Samples/Animation.h"
#include "Samples/Serialization.h"
#include "Samples/SynthCity.h"
#include "Samples/Animator.h"
#include "Samples/GpuAnimatorSample.h"
#include "Samples/CustomCrowdSample.h"
#include "Samples/RenderPipeline.h"
#include "Samples/DynamicModule.h"
#include "Samples/CharacterController.h"
#include "Samples/Navmesh.h"
#include "Samples/Boids.h"
#include "Samples/Sponza.h"
#include "Samples/Terrain.h"
#include "Samples/ProceduralTerrain2.h"
#include "Samples/Joint.h"
#include "Samples/LoadScene.h"
#include "Samples/AssetPacking.h"
#include "Samples/Package.h"
#include "Samples/Serializer.h"
#include "Samples/CubemapFramebuffer.h"
#include "Samples/ComputeShader.h"
#include "Samples/SSGI.h"
#include "Samples/UI.h"
#include "Samples/BatchRendererGroup.h"
#include "Samples/RenderBenchmarkSample.h"

#include "Samples/GPUSample1.h"
#include "Samples/GPUSample2.h"
#include "Samples/GPUSample3.h"
#include "Samples/GPUSample4.h"
#include "Samples/GPUSample5.h"
#include "Samples/GPUSample6.h"
#include "Samples/GPUSample7.h"
#include "Samples/GPUSample8.h"
#include "Samples/GPUSample9.h"
#include "Samples/GPUSample10.h"
#include "Samples/GPUSample11.h"

#include <OD/Graphics/Texture.h>
#include <OD/Core/CommandLineOptions.h>
#include <OD/Core/Instrumentor.h>
#include <charconv>
#include <filesystem>
#include <memory>

OD::ApplicationConfig GetStartAppConfig(){
    return OD::ApplicationConfig{
        0, 0,
        800, 600,
        "Game1"
    };
}

OD::Module* CreateMainModule(){
    const auto& args = OD::Application::GetArgs();
    const bool renderSample = args.size() > 1 && args[1] == "40";
    size_t firstOption = 2;
    // Sample 40 accepts a workload and camera path before the profile options.
    while(renderSample && firstOption < args.size() && args[firstOption].compare(0, 2, "--") != 0)
        ++firstOption;
    if(args.size() > firstOption && (args[1] == "10" ||
       (renderSample && args[firstOption].compare(0, 2, "--") == 0))){
        std::string path, frameText, warmupText, error;
        OD::CommandLineOptions profileOptions;
        profileOptions.Add("--capture-profile", path);
        profileOptions.Add("--profile-frames", frameText);
        profileOptions.Add("--profile-warmup", warmupText);
        unsigned int frames = 120, warmup = 60;
        auto parseCount = [](const std::string& text, unsigned int& value){
            if(text.empty()) return true;
            const auto end = text.data() + text.size();
            const auto result = std::from_chars(text.data(), end, value);
            return result.ec == std::errc{} && result.ptr == end && value <= 10000;
        };
        if(profileOptions.Parse({args.begin() + firstOption - 1, args.end()}, error)){
            if(path.empty() || !parseCount(frameText, frames) || frames == 0 || !parseCount(warmupText, warmup))
                error = "Usage: Sandbox <10|40> --capture-profile <path> [--profile-frames 1..10000] [--profile-warmup 0..10000]";
        }
        if(error.empty()){
            std::error_code pathError;
            const auto output = std::filesystem::absolute(std::filesystem::u8path(path), pathError);
            if(!pathError && OD::Instrumentor::CaptureCpuProfile(output, frames, warmup, [output](bool saved){
                if(saved) LogInfo("Saved CPU profile to %s", reinterpret_cast<const char*>(output.u8string().c_str()));
                else LogError("Could not save CPU profile to %s", reinterpret_cast<const char*>(output.u8string().c_str()));
                OD::Application::SetExitCode(saved ? 0 : 1);
                OD::Application::Quit();
            })){
                OD::Application::SetExitCode(1);
                if(renderSample) return new RenderBenchmarkSample(true);
                return new AnimatorSample();
            }
            error = "Could not start CPU profile capture";
        }
        auto invalid = std::make_unique<LoadSceneSample>();
        invalid->startupError = error;
        return invalid.release();
    }

    auto sceneSample = std::make_unique<LoadSceneSample>();
    OD::CommandLineOptions options;
    options.Add("--scene", sceneSample->scenePath);
    options.Add("--mode", sceneSample->mode);
    options.Add("--capture-viewport", sceneSample->capturePath);

    if(args.size() > 1 && (options.HasOptions(args) || args[1].compare(0, 2, "--") == 0)){
        if(options.Parse(args, sceneSample->startupError)){
            // Keep Content-relative asset paths and accept an existing path
            // relative to the caller before project startup changes directories.
            std::error_code error;
            if(!sceneSample->scenePath.empty() && std::filesystem::is_regular_file(sceneSample->scenePath, error)){
                const auto path = std::filesystem::absolute(sceneSample->scenePath, error);
                if(!error) sceneSample->scenePath = path.string();
            }
            if(!sceneSample->mode.empty() && sceneSample->mode != "edit" && sceneSample->mode != "play"){
                sceneSample->startupError = "Expected --mode edit or --mode play";
            }
            if(sceneSample->scenePath.empty()) sceneSample->scenePath = "Sandbox/Scenes/PBR.scene";
            if(sceneSample->startupError.empty() && !sceneSample->capturePath.empty()){
                const auto path = std::filesystem::absolute(sceneSample->capturePath, error);
                if(error) sceneSample->startupError = "Could not resolve the capture output path: " + error.message();
                else sceneSample->capturePath = path.u8string();
            }
        }
        return sceneSample.release();
    }

    int i = 36; //10; //-1; //35;

    #ifdef TestNewGPU_API
    i = 10; //34; //22; //10; //-4; //-3; //-2;
    #endif

    if(OD::Application::GetArgs().size() > 1) i = atoi(OD::Application::GetArgs()[1].c_str());
    
    if(i == -2) return new GPUSample1();
    if(i == -3) return new GPUSample2();
    if(i == -4) return new GPUSample3();
    if(i == -5) return new GPUSample4();
    if(i == -6) return new GPUSample5();
    if(i == -7) return new GPUSample6();
    if(i == -8) return new GPUSample7();
    if(i == -9) return new GPUSample8();
    if(i == -10) return new GPUSample9();
    if(i == -11) return new GPUSample10();
    if(i == -12) return new GPUSample11();

    if(i == -1) return sceneSample.release();
    
    if(i == 0) return new BaseMeshSample();
    if(i == 1) return new LoadModelSample();
    if(i == 2) return new LightSample();
    if(i == 3) return new ECSSample();
    //if(i == 4) return new Framebuffer_5();
    if(i == 5) return new PhysicsSample();
    //if(i == 6) return new AnimationSample();
    if(i == 8) return new SerializationSample();
    if(i == 9) return new SynthCitySample();
    if(i == 10) return new AnimatorSample();
    if(i == 37) return new GpuAnimatorSample();
    if(i == 38) return new CustomCrowdSample();
    if(i == 12) return new RenderPipelineSample();
    if(i == 16) return new DynamicModuleSample();
    if(i == 20) return new CharacterControllerSample();
    if(i == 21) return new NavmeshSample();
    if(i == 22) return new BoidsSample();
    if(i == 23) return new SponzaSample();
    if(i == 26) return new TerrainSample();
    if(i == 27) return new ProceduralTerrain2();
    if(i == 28) return new JointSample();
    if(i == 29) return new AssetPackingSample();
    if(i == 30) return new PackageSample();
    if(i == 31) return new SerializerSample();
    if(i == 32) return new CubemapFramebufferSample();
    if(i == 33) return new ComputeShaderSample();
    if(i == 34) return new SSGISample();
    if(i == 35) return new UISample();
    if(i == 36) return new BatchRendererGroupSample();
    if(i == 40) return new RenderBenchmarkSample();

    return new BaseMeshSample();
}
