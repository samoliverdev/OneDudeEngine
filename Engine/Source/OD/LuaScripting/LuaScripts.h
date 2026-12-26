#pragma once
#include "OD/Scene/System.h"
#include "OD/Serialization/SerializationBase.h"
#include "OD/Core/Lua.h"
#include "OD/Core/Ref.h"
#include "OD/Core/Math.h"
#include <map>
#include <variant>
#include "OD/Core/Module.h"

namespace OD{

using LuaTable = std::map<std::string, struct LuaValue>;

struct LuaValue : std::variant<
    int, float, bool, std::string, LuaTable, Vector3
> {
    using Base = std::variant<int, float, bool, std::string, LuaTable, Vector3>;
    using Base::Base;

    /*template <class Archive>
    void serialize(Archive& ar) {
        std::visit([&](auto& val) {
            ar(val);
        }, *this);
    }*/

    template <class Archive>
    void save(Archive& ar) const {
        ArchiveDumpNamed(ar, "index", this->index());
        std::visit([&](auto& val) {
            ArchiveDumpNamed(ar, "value", val);
        }, *this);
    }

    template <class Archive>
    void load(Archive& ar) {
        std::size_t index;
        ArchiveDumpNamed(ar, "index", index);

        switch (index) {
            case 0: { int v; ArchiveDumpNamed(ar, "value", v); *this = v; break; }
            case 1: { float v; ArchiveDumpNamed(ar, "value", v); *this = v; break; }
            case 2: { bool v; ArchiveDumpNamed(ar, "value", v); *this = v; break; }
            case 3: { std::string v; ArchiveDumpNamed(ar, "value", v); *this = v; break; }
            case 4: { LuaTable v; ArchiveDumpNamed(ar, "value", v); *this = v; break; }
            case 5: { Vector3 v; ArchiveDumpNamed(ar, "value", v); *this = v; break; } // ← Vector3 case
            default:
                throw std::runtime_error("Invalid LuaValue variant index");
        }
    }
};

struct OD_API LuaScriptComponent{
    friend struct LuaScriptSystem;

    LuaScriptComponent() = default;
    ~LuaScriptComponent() = default;

    LuaScriptComponent(const LuaScriptComponent& other);
    LuaScriptComponent(LuaScriptComponent&& other);
    LuaScriptComponent& operator=(const LuaScriptComponent& other);
    LuaScriptComponent& operator=(LuaScriptComponent&& other);

    //friend class cereal::access;
    template <class Archive>
    void serialize(Archive& ar){
        ArchiveDumpNVP(ar, scriptPath);
        ArchiveDumpNVP(ar, saveData);
    }

    static void OnGui(Entity& e, Scene& scene);

    std::string scriptPath;
private:
    sol::protected_function OnStart;
    sol::protected_function OnDestroy;
    sol::protected_function OnUpdate;
    sol::table data;
    bool hasInited = false;
    bool hasStarted = false;

    LuaValue saveData = LuaTable{};
};

struct OD_API LuaScriptSystem: public System{
    LuaScriptSystem(){ name = "LuaScriptSystem"; }

    virtual void OnInit(Scene& scene) override;
    virtual void OnEnd(Scene& scene) override;

    virtual void Update(Scene& scene) override;
    inline bool ExecuteAlways() override { return true; }

private:
    Ref<sol::state> lua;
    static void OnDestroyScript(entt::registry & r, entt::entity e);
};

class OD_API LuaModule: public Module{
public:
    LuaModule(){ name = "LuaModule"; }
    void OnInit() override;
    void OnExit() override;
    void OnUpdate(float deltaTime) override;
    void OnRender(float deltaTime) override;
    void OnGUI() override;
    void OnResize(int width, int height) override;
private: 
    Ref<sol::state> lua;
};

void LuaScriptModuleInit();

}
