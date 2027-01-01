#pragma once
#include <OD/Core/Module.h>
#include <OD/RenderPipeline/BatchRendererGroup.h>

namespace OD { class Editor; }

struct BatchRendererGroupSample : public OD::Module {
    BatchRendererGroupSample() : batch() { name = "BatchRendererGroupSample"; }
    void OnInit() override;
    void OnUpdate(float deltaTime) override;
    void OnRender(float deltaTime) override;
    void OnGUI() override;
    void OnResize(int width, int height) override;
    void OnExit() override;

private:
    OD::BatchRendererGroup batch;
    OD::Ref<OD::BatchRendererGroup> group;
    OD::BatchID grid = 0;
    OD::Entity camera = EntityNull;
    float time = 0;
    bool animate = true;
    int frames = 0;
    std::string capture;
    OD::Editor* editor = nullptr;
};
