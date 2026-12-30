#pragma once
#include <optional>
#include <random>
#include <OD/Scene/Scene.h>
#include <OD/Core/Color.h>
#include <OD/Core/Action.h>
#include <OD/Graphics/Material.h>
#include <OD/Graphics/Model.h>
#include <OD/Graphics/Shader.h>
#include <OD/Graphics/InstancingBuffer.h>
#include <OD/RenderPipeline/RendererFeature.h>
#include <OD/RenderPipeline/RenderContext.h>
#include <OD/Serialization/ImGuiArchive.h>
#include <OD/Physics/PhysicsSystem.h>
#include "Standard/Ultis/ImGradientHDR.h"
#include "Standard/Ultis/AnimationCurve.h"

namespace OD{
    class Material;
    class PhysicsSystem;
}

using namespace OD;

namespace Standard{

class ParticleEmiter;
struct ParticleData;
struct ParticleRunningData;

class IParticleSpawnModule{
public:
    virtual void OnGui(){}
    virtual void OnStartSpawnUpdate(ParticleEmiter& system, std::mt19937* random){};
    virtual void OnSpawnUpdate(ParticleEmiter& system, float delta, std::mt19937* random){};
};

class IInitParticleModule{
public:
    virtual void OnGui(){}
    virtual void OnInitParticle(ParticleData& particle, std::mt19937* random){};
};

class IParticleUpdateModule{
public:
    virtual void OnGui(){}
    virtual void OnParticleUpdate(ParticleData& particle, ParticleRunningData& runningData){};
};

class SpawnModule: public IParticleSpawnModule{
public:
    int singleBustEmiterCount = 0;
    float overTimeEmiterRate = 25;

    template <class Archive>
    void serialize(Archive& ar){
        ArchiveDumpNVP(ar, singleBustEmiterCount);
        ArchiveDumpNVP(ar, overTimeEmiterRate);
    }

    void Reset(){ emissionAccumulator = 0; }
    void OnGui() override;
    void OnStartSpawnUpdate(ParticleEmiter& system, std::mt19937* random) override;
    void OnSpawnUpdate(ParticleEmiter& system, float delta, std::mt19937* random) override;
private:
    float emissionAccumulator = 0; 
};

class InitialLifeModule: public IInitParticleModule{
public:
    float minLife = 1;
    float maxLife = 2;

    template <class Archive>
    void serialize(Archive& ar){
        ArchiveDumpNVP(ar, minLife);
        ArchiveDumpNVP(ar, maxLife);
    }

    void OnGui() override;
    void OnInitParticle(ParticleData& particle, std::mt19937* random) override;
};

class InitialVelocityModule: public IInitParticleModule{
public:
    Vector3 minVelocity = {-1, 1, -1};
    Vector3 maxVelocity = {1, 2, 1};

    template <class Archive>
    void serialize(Archive& ar){
        ArchiveDumpNVP(ar, minVelocity);
        ArchiveDumpNVP(ar, maxVelocity);
    }

    void OnGui() override;
    void OnInitParticle(ParticleData& particle, std::mt19937* random) override;
};

class InitialRotationModule: public IInitParticleModule{
public:
    float minRotation = 0;
    float maxRotation = 0;

    template <class Archive>
    void serialize(Archive& ar){
        ArchiveDumpNVP(ar, minRotation);
        ArchiveDumpNVP(ar, maxRotation);
    }

    void OnGui() override;
    void OnInitParticle(ParticleData& particle, std::mt19937* random) override;
};

class InitialSizeModule: public IInitParticleModule{
public:
    bool uniforSize = true;
    Vector3 minSize = {1,1,1};
    Vector3 maxSize = {1,1,1};

    template <class Archive>
    void serialize(Archive& ar){
        ArchiveDumpNVP(ar, minSize);
        ArchiveDumpNVP(ar, maxSize);
        ArchiveDumpNVP(ar, uniforSize);
    }

    void OnGui() override;
    void OnInitParticle(ParticleData& particle, std::mt19937* random) override;
};

class InitialColorModule: public IInitParticleModule{
public:
    Color color = {1, 1, 1, 1};

    template <class Archive>
    void serialize(Archive& ar){
        ArchiveDumpNVP(ar, color);
    }

    void OnGui() override;
    void OnInitParticle(ParticleData& particle, std::mt19937* random) override;
};

class UpdaterModule: public IParticleUpdateModule{
public:
    float gravityModifier = 0;

    template <class Archive>
    void serialize(Archive& ar){
        ArchiveDumpNVP(ar, gravityModifier);
    }

    void OnGui() override;
    void OnParticleUpdate(ParticleData& particle, ParticleRunningData& runningData) override;
};

class SizeOverLifetimeModule: public IParticleUpdateModule{
public:
    bool enable = false;
    float minSizeScale = 0;
    float maxSizeScale = 1;

    AnimationCurve curve = {
        {
            Keyframe(0.0f, 0.0f, CurveType::Linear),
            Keyframe(1.0f, 1.0f, CurveType::Linear)
        }
    };
    bool showCurve = false;

    template <class Archive>
    void serialize(Archive& ar){
        ArchiveDumpNVP(ar, enable);
        ArchiveDumpNVP(ar, minSizeScale);
        ArchiveDumpNVP(ar, maxSizeScale);

        ArchiveDumpNVP(ar, curve);
    }

    void OnGui() override;
    void OnParticleUpdate(ParticleData& particle, ParticleRunningData& runningData) override;
};

class ColorOverLifetimeModule: public IParticleUpdateModule{
public:
    bool enable = false;
    Color colorA = {0, 0, 0, 1};
    Color colorB = {1, 1, 1, 1};
    
    ImGradientHDRState gradient;

    template <class Archive>
    void serialize(Archive& ar){
        ArchiveDumpNVP(ar, enable);
        ArchiveDumpNVP(ar, colorA);
        ArchiveDumpNVP(ar, colorB);

        ArchiveDumpNVP(ar, gradient);
    }

    void OnGui() override;
    void OnParticleUpdate(ParticleData& particle, ParticleRunningData& runningData) override;
};

class LimitVelocityOverLifetimeModule : public IParticleUpdateModule {
public:
    bool enable = false;

    // Unity-like modes
    bool separateAxes = false;

    float speed = 1.0f;          // max magnitude
    Vector3 speedXYZ = {1,1,1};  // max per-axis

    float dampen = 0.0f;         // 0 = hard clamp, 1 = smooth damping

    template <class Archive>
    void serialize(Archive& ar){
        ArchiveDumpNVP(ar, enable);
        ArchiveDumpNVP(ar, separateAxes);
        ArchiveDumpNVP(ar, speed);
        ArchiveDumpNVP(ar, speedXYZ);
        ArchiveDumpNVP(ar, dampen);
    }

    void OnGui() override;
    void OnParticleUpdate(ParticleData& particle, ParticleRunningData& runningData) override;
};

class CollisionPhysicModule: public IParticleUpdateModule{
public:
    bool enable = false;
    float rayOffset = 0.1f;
    int maxCollisionsCount = -1;
    LayerMask mask; 

    Action<void(Entity source, RayResult& result)> onCollision;
    bool isGlobalSpace = false;
    Matrix4 worldModel;
    Transform globalTrans;
    Scene* scene;
    Entity source;
    int* curParticleCollisionCount;
    PhysicsSystem* physicsSystem;

    template <class Archive>
    void serialize(Archive& ar){
        ArchiveDumpNVP(ar, enable);
        ArchiveDumpNVP(ar, rayOffset);
        ArchiveDumpNVP(ar, maxCollisionsCount);
        ArchiveDumpNVP(ar, mask);
    }

    void OnGui() override;
    void OnParticleUpdate(ParticleData& particle, ParticleRunningData& runningData) override;
};

struct RendererModule{
    Ref<Material> material = ResourceManager::Get().Create<Material>(ResourceManager::Get().LoadByPath<Shader>("Standard/Shaders/UnlitParticleBlend"), true);
    Ref<Model> model = ResourceManager::Get().LoadByPath<Model>("Engine/Models/Cube.obj"); //Model::CreateFromFile(*mesh, "Engine/Models/Cube.obj", {nullptr, 1, false});

    enum class Orientation{ World, Velocity, View, ViewPlusVelocity};

    Orientation orientation;

    template <class Archive>
    void serialize(Archive& ar){
        ResourceRefSerialize<Material> matRef(material);
        ArchiveDumpNVP(ar, matRef);

        ResourceRefSerialize<Model> modelRef(model);
        ArchiveDumpNVP(ar, modelRef);

        ArchiveDumpNVP(ar, orientation);
    }

    void OnGui();
};

struct ParticleData{
    Vector3 pos = Vector3Zero;
    Vector3 lastPos = Vector3Zero;
    Vector3 vel = Vector3Zero;
    Vector3 startSize = Vector3One;
    Vector3 size = Vector3One;
    Color color = Color(1, 1, 1, 1);
    float frameOffset = 0;
    float startLife = 0;
    float life = 0;
    float cameradistance;
    float rotation = 0;
    bool handleCollision = false;

    inline bool IsDead(){ return life <= 0; }

    inline bool operator<(ParticleData& that){
        return this->cameradistance > that.cameradistance; // Sort in reverse order : far particles drawn first.
    }
};

struct ParticleRunningData{
    float delta;
    float lifetime;
};

class ParticleEmiter{
public:
    friend struct PaticleComponent;
    friend class ParticleSystem;
    friend class ParticleRendererFeature;

    enum class State{Stop, Running};
    enum class SimulationSpace{ WorldSpace, Local};

    void OnGui();

    void Reset();
    void Play();
    void Stop();
    State CurState();

    void SetMaxParticle(int maxParticle);

    int GetNewParticle();
    void FreeParticle(int index);

    void Update(Scene& scene, Entity e, TransformComponent& trans, Vector3 camPos);
    void Sort();
    void SubmitDrawData(InstancingBuffer& buffer, const Matrix4& root = Matrix4Identity, const Camera* cam = nullptr);

    void SpawnNewParticle(std::mt19937* random = nullptr);

    inline CollisionPhysicModule& GetCollisionPhysicModule(){ return collisionPhysicModule; }

    template <class Archive>
    void serialize(Archive& ar){
        ArchiveDumpNVP(ar, isLooping);
        ArchiveDumpNVP(ar, duration);

        ArchiveDumpNVP(ar, maxParticles);
        ArchiveDumpNVP(ar, delay);
        ArchiveDumpNVP(ar, simulationSpace);

        ArchiveDumpNVP(ar, spawnModule);
        ArchiveDumpNVP(ar, initialLifeModule);
        ArchiveDumpNVP(ar, initialVelocityModule);
        ArchiveDumpNVP(ar, initialSizeModule);
        ArchiveDumpNVP(ar, initialRotationModule);
        ArchiveDumpNVP(ar, initialColorModule);

        ArchiveDumpNVP(ar, updaterModule);
        ArchiveDumpNVP(ar, sizeOverLifetimeModule);
        ArchiveDumpNVP(ar, colorOverLifetimeModule);
        ArchiveDumpNVP(ar, limitVelocityOverLifetimeModule);
        ArchiveDumpNVP(ar, collisionPhysicModule);

        ArchiveDumpNVP(ar, rendererModule);
        ArchiveDumpNVP(ar, flipbookFrames);
        ArchiveDumpNVP(ar, flipbookCycles);
        ArchiveDumpNVP(ar, randomStartFrame);
        ArchiveDumpNVP(ar, customData);
    }
    
    ParticleEmiter() = default;
    
    //TODO: This can be bug, see DEFINE_COPY_MOVE_CONSTRUCTORS_SHARED comments, Review this later
    DEFINE_COPY_MOVE_CONSTRUCTORS_SHARED(ParticleEmiter, {
        COPY_OR_MOVE(isLooping);
        COPY_OR_MOVE(duration);

        COPY_OR_MOVE(maxParticles);
        COPY_OR_MOVE(delay);
        COPY_OR_MOVE(simulationSpace);

        COPY_OR_MOVE(spawnModule);
        COPY_OR_MOVE(initialLifeModule);
        COPY_OR_MOVE(initialVelocityModule);
        COPY_OR_MOVE(initialRotationModule);
        COPY_OR_MOVE(initialSizeModule);
        COPY_OR_MOVE(initialColorModule);
        
        COPY_OR_MOVE(updaterModule);
        COPY_OR_MOVE(sizeOverLifetimeModule);
        COPY_OR_MOVE(colorOverLifetimeModule);
        COPY_OR_MOVE(limitVelocityOverLifetimeModule);
        COPY_OR_MOVE(collisionPhysicModule);

        COPY_OR_MOVE(rendererModule);
        COPY_OR_MOVE(flipbookFrames);
        COPY_OR_MOVE(flipbookCycles);
        COPY_OR_MOVE(randomStartFrame);
        COPY_OR_MOVE(customData);
    });

private:    
    Ref<InstancingBuffer> dataBuffer = InstancingBuffer::Create();

    bool isLooping = true;
    float duration = 5;
    int maxParticles = 100;
    float delay = 0;
    SimulationSpace simulationSpace;

    State state = State::Stop;
    float curDelayTime = 0;
    float runningTime = 0;

    Transform currentGlobalTrans;

    std::vector<ParticleData> particles;
    int flipbookFrames = 1;
    float flipbookCycles = 1.0f;
    bool randomStartFrame = false;
    float customData = 0.0f;
    std::vector<ParticleInstanceData> drawData;
    std::vector<int> freeParticles;
    int currentParticleIndex = 0;
    int particlesCount = 0;
    int curParticleCollisionCount = 0;
    bool hasStarted = false;

    SpawnModule spawnModule;
    InitialLifeModule initialLifeModule;
    InitialVelocityModule initialVelocityModule;
    InitialRotationModule initialRotationModule;
    InitialSizeModule initialSizeModule; 
    InitialColorModule initialColorModule;
    
    UpdaterModule updaterModule;
    SizeOverLifetimeModule sizeOverLifetimeModule;
    ColorOverLifetimeModule colorOverLifetimeModule;
    LimitVelocityOverLifetimeModule limitVelocityOverLifetimeModule;
    CollisionPhysicModule collisionPhysicModule;

    RendererModule rendererModule;

    std::vector<IParticleSpawnModule*> spawnModules;// = {&spawnModule};
    std::vector<IInitParticleModule*> initParticleModules;// = {&initialLifeModule, &initialVelocityModule};
    std::vector<IParticleUpdateModule*> updateModules;// = {&updaterModule, &sizeOverLifeTimeModule};

    //void SpawnParticle(Particle &particle);

    void BindModules();
    void PrepareUpdate(Scene& scene, Entity e, TransformComponent& trans);
    void Simulate(float delta, Vector3 camPos, std::mt19937* previewRandom = nullptr);
};

class ParticleSystem{
public:
    friend struct PaticleComponent;
    friend class ParticleRendererFeature;

    void OnGui();
    bool IsPlaying();
    float PlaybackTime() const { return currentTime; }
    void Play();
    void Stop();

    void Update(Scene& scene, Entity e, TransformComponent& trans, Vector3 camPos);

    inline std::vector<ParticleEmiter>& Emiters(){ return emiters; }

    template <class Archive>
    void serialize(Archive& ar){
        ArchiveDumpNVP(ar, emiters);
    }

private:
    std::vector<ParticleEmiter> emiters = {ParticleEmiter()};
    float currentTime = 0.0f;
    bool paused = false;
    bool resimulate = false;
    std::optional<float> requestedTime;
};

struct ParticleComponent{
    ParticleSystem particleSystem;
    
    static void OnGui(Entity e, Scene& scene);

    template <class Archive>
    void serialize(Archive& ar){
        ArchiveDumpNVP(ar, particleSystem);
    }
};

class ParticleRendererFeature: public RendererFeatureBase<ParticleRendererFeature>{
public:
    ParticleRendererFeature();
    void OnCollectRenderData(Scene& scene, RenderContext& context, std::vector<RenderData>& outRenderData) override;
    void OnCollectRenderData(Scene& scene, RenderContext& context, ChunkedVector<RenderData>& data) override;
private:
    Ref<Material> material = nullptr;
    Ref<Model> mesh = nullptr;
};

class ParticleManageSystem: public System{
public:
    ParticleManageSystem(){ name = "ParticleManageSystem"; }
    int Type() override;
    bool ExecuteAlways() override;
    void Update(Scene& scene) override;
};

}
