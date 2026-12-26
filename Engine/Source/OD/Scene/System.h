#pragma once
#include "SceneFwd.h"
#include <string>

namespace OD{

class OD_API System{
public:
    virtual ~System(){}

    virtual void OnInit(Scene& scene){} // Called a System Constructor
    virtual void OnEnd(Scene& scene){} // Called a System Destructor

    virtual void OnStart(Scene& scene){} // Call On Start running scene
    virtual void OnStop(Scene& scene){} // Call On Stop running scene

    virtual int Type(){ return SystemType::Stand; } //FIXME: Maybe Rename
    virtual void Update(Scene& scene){}
    virtual void AnimationUpdate(Scene& scene){}
    virtual void PrePhysicsUpdate(Scene& scene){}
    virtual void FixedPhysicsUpdate(Scene& scene){}
    virtual void PostPhysicsUpdate(Scene& scene){}
    virtual void LateUpdate(Scene& scene){}
    virtual void Render(Scene& scene){}
    virtual void OnDrawGizmos(Scene& scene, Camera& cam){} //FIXME: Maybe Add a SystemType::OnDrawGizmos
    virtual void OnDrawGizmosSelected(Scene& scene, Camera& cam, Entity entity){} //FIXME: Maybe Add a SystemType::OnDrawGizmosSelected

    virtual int ExecutionSortPriority(SystemType type){ return 1; }
    virtual bool ExecuteAlways(){ return false; }

    inline const std::string& Name(){ return name; }

protected:
    std::string name;
};

}
