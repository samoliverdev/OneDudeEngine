#pragma once
#include "OD/Core/Assert.h"

#ifndef ENTT_ASSERT
    #define ENTT_ASSERT(condition, msg) Assert((condition) && (msg))
#endif

#include <entt/entity/fwd.hpp>
#include <entt/entity/entity.hpp> // entt::null

namespace OD{

using Entity = entt::entity;
using Registry = entt::registry;
#define EntityNull entt::null

class OD_API Scene;
class OD_API System;
class OD_API TransformComponent;
struct OD_API InfoComponent;
struct OD_API GlobalSceneData;
struct OD_API EntityHandle;
struct OD_API SelfDisable;
struct OD_API SkipDraw;
struct OD_API DontSave;
struct OD_API HideInEditor;
class Prefab;
class Model;
struct Camera;

enum class EntityType;

// An unscoped enum without a fixed underlying type needs its definition.
enum SystemType{
    None = 0,
    Stand = 1 << 1,
    Animation = 1 << 2,
    PrePhysics = 1 << 3,
    FixedPhysics = 1 << 4,
    PostPhysics = 1 << 5,
    Late = 1 << 6,
    Renderer = 1 << 7
};

OD_API GlobalSceneData& GetGlobalSceneData();

#define EmptyComponentBody char _dummy = 0; \
    template <class Archive> void serialize(Archive & ar){} 

}
