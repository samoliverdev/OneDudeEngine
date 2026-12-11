#pragma once

#include <OD/Core/Module.h>
#include <OD/Core/Math.h>
#include <memory>

namespace OD { class Scene; }

struct CustomCrowdSample final : OD::Module {
    CustomCrowdSample();
    ~CustomCrowdSample() override;
    void OnInit() override;
    void OnUpdate(float deltaTime) override;
    void OnGUI() override;
    void OnExit() override;

private:
    void HandleViewportPush();
    void HandleGameWindowPush();
    void QueuePushFromScreenPoint(OD::Vector2 uv);
    void BakeFloor(OD::Scene& scene);
    struct Simulation;
    std::unique_ptr<Simulation> simulation;
};
