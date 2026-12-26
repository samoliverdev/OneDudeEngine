#pragma once
#include "System.h"
#include "OD/Core/Ref.h"

namespace OD{

class Framebuffer;
class Transform;

class OD_API BaseRenderPipeline: public System{
public:
    //BaseRenderPipeline(Scene* inScene):System(inScene){}

    virtual void SetOverrideFrameBuffer(Ref<Framebuffer> out) = 0;
    virtual void SetOverrideCamera(Camera* cam, const Transform& trans) = 0;
    virtual Ref<Framebuffer> FinalColor() = 0;

    //TODO: Change this to uint32_t
    virtual int ReadEntityId(int x, int y){ return 0; }
};

}
