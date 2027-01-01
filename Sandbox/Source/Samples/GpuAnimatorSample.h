#pragma once

#include <OD/Core/Module.h>
#include <OD/Core/Ref.h>

namespace OD{
    class Model;
    class Texture2D;
}

using namespace OD;

struct GpuAnimatorSample: OD::Module{
    Ref<Model> model;
    Ref<Texture2D> animationTexture;

    GpuAnimatorSample(){ name = "GpuAnimatorSample"; }
    void OnInit() override;
    void OnUpdate(float deltaTime) override;
    void OnRender(float deltaTime) override;
    void OnGUI() override;
    void OnResize(int width, int height) override;
    void OnExit() override;
};
