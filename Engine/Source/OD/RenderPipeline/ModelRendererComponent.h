#pragma once
#include "SkinnedPalette.h"
#include "OD/Defines.h"
#include "OD/Graphics/Culling.h"
#include "OD/Graphics/Model.h"
#include "OD/Serialization/SerializationCore.h"
#include "OD/Scene/Ecs.h"
#include "OD/Core/Color.h"

namespace OD{

class Model;
class Scene;
class UniformBuffer;

class StandRenderPipeline;

struct OD_API StaticRendererComponent{
    struct OD_API alignas(16) StaticData{
        Matrix4 m;
        AABB aabb;
        bool isDirt = true;
        int gpuBindPoseIndex = -1;
    };
    StaticData meshData;
    AlignedVector<StaticData> staticDatas;
    struct GpuSource{
        uint32_t resource = INVALID_RESOURCE_ID;
        uint32_t revision = 0;
        Vector3 center = Vector3Zero;
        Vector3 extents = Vector3Zero;

        bool Update(uint32_t id, uint32_t version, const AABB& bounds){
            if(resource == id && revision == version && center == bounds.center && extents == bounds.extents) return false;
            resource = id;
            revision = version;
            center = bounds.center;
            extents = bounds.extents;
            return true;
        }
    };
    GpuSource gpuMeshSource;
    GpuSource gpuModelSource;

    StaticRendererComponent() = default;
    StaticRendererComponent(const StaticRendererComponent&) {}
    StaticRendererComponent& operator=(const StaticRendererComponent& other){
        if(this != &other){
            meshData = {};
            staticDatas.clear();
            gpuMeshSource = {};
            gpuModelSource = {};
        }
        return *this;
    }
    StaticRendererComponent(StaticRendererComponent&&) = default;
    StaticRendererComponent& operator=(StaticRendererComponent&&) = default;

    template <class Archive> void serialize(Archive& ar){}
};

struct OD_API ModelRendererComponent{
    friend class StandRenderPipeline;
    friend class RenderContext;
    friend struct SkinnedModelRendererComponent;

    struct alignas(16) RenderData{
        Matrix4 model;
        AABB aabb;
    };

    Pose finalPose;
    Transform localTransform;
    AlignedVector<RenderData> renderData;
    Ref<Material> customShadowPass = nullptr;
    Vector4 customData;
    bool useCustomData = false;
    bool castShadow = true;
    bool draw = true;
    enum class OccluderType{ Off, Box, Mesh };
    struct OccluderBox{
        Vector3 center = Vector3Zero;
        Vector3 size = Vector3One;

        template <class Archive>
        void serialize(Archive& ar){
            ArchiveDumpNVP(ar, center);
            ArchiveDumpNVP(ar, size);
        }
    };

    OccluderType occluderType = OccluderType::Off;
    OccluderBox occluderBox;

    bool useLods = false;
    // Minimum screen height in tenths of a percent (500 = 50%). The last level extends to zero.
    std::vector<int> lodThresholdsPermille;
    Vector2 GetLodRange(int level) const;

    static void OnGui(Entity& e, Scene& scene);

    inline Ref<Model> GetModel() const { return model; }
    void SetModel(Ref<Model> m);

    inline void SetAABB(Vector3 center = Vector3Zero, Vector3 size = Vector3One){
        boundingVolume = AABB(center, size.x, size.y, size.z);
    }

    inline int GetSubMeshIndex(){ return subMeshIndex; }
    inline void SetSubMeshIndex(int v){
        subMeshIndex = v;
        if(v < -1) subMeshIndex = -1;
        if(model != nullptr && v >= static_cast<int>(model->meshs.size())) subMeshIndex = model->meshs.size()-1;
    }

    inline std::vector<Ref<Material>>& GetMaterialsOverride(){ return materialsOverride; }
    inline const std::vector<bool>& GetRenderTargetVisibility() const { return renderTargetVisibility; }

    AABB GetAABB() const;
    AABB GetGlobalAABB(TransformComponent& transform);
    AABB GetGlobalAABB(Transform& transform);

    template <class Archive>
    void serialize(Archive& ar){
        ArchiveDumpNVP(ar, localTransform);
        ArchiveDumpNVP(ar, subMeshIndex);
        ArchiveDumpNVP(ar, boundingVolume);
        ArchiveDumpNVP(ar, renderTargetVisibility);

        ArchiveDumpNVP(ar, castShadow);

        ResourceRefSerialize<Model> modelRef(model);
        ArchiveDumpNVP(ar, modelRef);

        ResourceVectorRefSerialize<Material> materialVectorRef(materialsOverride);
        ArchiveDumpNVP(ar, materialVectorRef);

        ResourceRefSerialize<Material> _customShadowPass(customShadowPass);
        ArchiveDumpNamed(ar, "customShadowPass", _customShadowPass);
        ArchiveDumpNVP(ar, occluderType);
        ArchiveDumpNVP(ar, occluderBox);
        SerializeLods(ar);

        if(model && GetRenderTargetVisibility().size() != model->renderTargets.size()){
            renderTargetVisibility.resize(model->renderTargets.size());
            for(int i = 0; i < renderTargetVisibility.size(); i++){
                renderTargetVisibility[i] = true;
            }
        }
    }
protected:
    void DrawLodControls();
    int GetLodThresholdPermille(size_t index) const;

    template<class Archive> void SerializeLods(Archive& ar){
        if constexpr(Archive::is_loading::value){
            useLods = false;
            lodThresholdsPermille.clear();
        }else if(!useLods && lodThresholdsPermille.empty()){
            return;
        }
        ArchiveDumpNVP(ar, useLods);
        ArchiveDumpNVP(ar, lodThresholdsPermille);
    }

    AABB boundingVolume;
    std::vector<bool> renderTargetVisibility;
    std::vector<Ref<Material>> materialsOverride;
    Ref<Model> model = nullptr;
    int subMeshIndex = -1;
    //Sphere boundingVolumeSphere;
    bool boundingVolumeIsDirty = true;
};

struct OD_API SkinnedModelRendererComponent: public ModelRendererComponent, public SkinnedPalette{
    friend class StandRenderPipeline;
    friend class RenderContext;
    
    Pose finalPose;
    Transform skeletonTransform;
    AlignedVector<Matrix4> posePalette;
    std::vector<Entity> skeletonEntities;
    std::vector<Entity> skeletonEntities2;
    std::vector<int> skeletonSockets;
    bool postUpdatePosePalette = false;
    bool updateWhenOffscreen = false;

    static void OnGui(Entity& e, Scene& scene);
    
    //INFO: Bug if is called in editor scene the skeletonEntities are linked with editor scene not the running scene
    void CreateSkeletonEntites(Entity& selfEntity, Scene& scene);
    void UpdateSkeletonEntites(Pose& animatedPose, Scene& scene);
    void UpdateSkeletonEntitesIn(Pose& animatedPose, Scene& scene);

    void CreateSkeletonEntites2(Entity& selfEntity, Scene& scene);
    void UpdateSkeletonEntites2(Pose& animatedPose, Scene& scene);

    inline void UpdatePosePalette(){
        finalPose = model->skeleton.GetRestPose();
        GetModel()->skeleton.GetRestPose().GetMatrixPalette(posePalette, model->skeleton.GetInvBindPose());
    }

    template <class Archive>
    void serialize(Archive& ar){
        ArchiveDumpNVP(ar, localTransform);
        ArchiveDumpNVP(ar, subMeshIndex);
        ArchiveDumpNVP(ar, boundingVolume);
        ArchiveDumpNVP(ar, renderTargetVisibility);

        ArchiveDumpNVP(ar, castShadow);

        ArchiveDumpNVP(ar, updateWhenOffscreen);
        ArchiveDumpNVP(ar, useSkinnedData);

        ResourceRefSerialize<Model> modelRef(model);
        ArchiveDumpNVP(ar, modelRef);

        ResourceVectorRefSerialize<Material> materialVectorRef(materialsOverride);
        ArchiveDumpNVP(ar, materialVectorRef);

        ResourceRefSerialize<Material> _customShadowPass(customShadowPass);
        ArchiveDumpNamed(ar, "customShadowPass", _customShadowPass);
        SerializeLods(ar);
    }
};

struct OD_API GizmosDrawComponent{
    Vector3 center = {0, 0, 0};
    Vector3 size = {0.05f, 0.05f, 0.05f};
    Color color = {0, 1, 0, 1};

    template <class Archive> 
    void serialize(Archive& ar){
        ArchiveDumpNVP(ar, center);
        ArchiveDumpNVP(ar, size);   
        ArchiveDumpNVP(ar, color);    
    }
};

};
