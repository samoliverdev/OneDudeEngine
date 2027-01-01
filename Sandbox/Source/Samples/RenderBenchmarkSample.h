#pragma once

#include <OD/Core/Module.h>
#include <OD/Core/Math.h>
#include <OD/Scene/SceneFwd.h>
#include <string>
#include <vector>

namespace OD { class Editor; }

struct RenderBenchmarkSample final : OD::Module {
    explicit RenderBenchmarkSample(bool profile = false)
        : profile(profile){ name = "RenderBenchmarkSample"; }
    void OnInit() override;
    void OnUpdate(float dt) override;
    void OnRender(float) override {}
    void OnGUI() override;
    void OnResize(int, int) override {}
    void OnExit() override {}

private:
    bool profile;
    int cpuFrames = 0;
    double renderUs = 0, prepUs = 0;
    double renderMs = 0, prepMs = 0;
    void UpdateCpuTimings();
    OD::Editor* editor = nullptr;
    struct Motion {
        OD::Entity entity;
        OD::Vector3 origin;
        float phase;
    };
    std::vector<Motion> props;
    std::vector<OD::Entity> moving;
    bool allDynamic = false;
    OD::Entity camera = EntityNull;
    float time = 0;
    int frames = 0;
    bool animate = true;
    std::string capture;
};
