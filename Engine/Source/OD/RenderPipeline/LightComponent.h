#pragma once
#include "OD/Defines.h"
#include "OD/Core/Color.h"
#include "OD/Scene/ECS.h"
#include "OD/Serialization/SerializationBase.h"

namespace sol{ class state; }

namespace OD{

class Scene;

struct OD_API LightComponent{
    friend class StandRenderPipeline;

    enum class Type{ Directional, Point, Spot };

    Type type = Type::Directional;
    Color color = {1,1,1,1};
    
    float intensity = 1;
    float specular = 1;
    float falloff = 1;

    float radius = 5;

    float coneAngleInner = 45;
    float coneAngleOuter = 45;
    
    bool renderShadow = true;
    float shadowStrength = 1;
    float shadowBias;
    float shadowNormalBias;

    static void OnGui(Entity& e, Scene& scene);

    template <class Archive>
    void serialize(Archive & ar){
        ArchiveDumpNVP(ar, type);
        ArchiveDumpNVP(ar, color);
        ArchiveDumpNVP(ar, intensity);
        ArchiveDumpNVP(ar, falloff);
        ArchiveDumpNVP(ar, radius);
        ArchiveDumpNVP(ar, coneAngleInner);
        ArchiveDumpNVP(ar, coneAngleOuter);
        ArchiveDumpNVP(ar, renderShadow);
        ArchiveDumpNVP(ar, shadowStrength);
        ArchiveDumpNVP(ar, shadowBias);
        ArchiveDumpNVP(ar, shadowNormalBias);
    }

    static void CreateLuaBind(sol::state& lua);
};

}