#pragma once
#include "OD/Core/Resource.h"
#include "OD/Platform/OpenGL/GL.h"
#include "OD/Core/Math.h"
#include <cstdint>
#include <cstddef>
#include "OD/Gfx/Gfx.h"

namespace OD{

struct ParticleInstanceData{
    Vector4 row0, row1, row2;
    std::uint16_t color[4];
    float frame, customData;
};
static_assert(sizeof(ParticleInstanceData) == 64 && offsetof(ParticleInstanceData, color) == 48 &&
              offsetof(ParticleInstanceData, frame) == 56 && offsetof(ParticleInstanceData, customData) == 60);

class OD_API InstancingBuffer: public Resource{
    friend class Graphics;
    friend class OpenGLGraphicsDevice;
public:
    static Ref<InstancingBuffer> Create();

    InstancingBuffer();
    ~InstancingBuffer();
    
    bool IsValid();
    //void SetData(const void* data, unsigned int size, unsigned int offset = 0);
    
    void SetData(const Matrix4* data, unsigned int count);
    void SetData(const Matrix4x3* data, unsigned int count);

    void SetParticleData(const ParticleInstanceData* data, unsigned int count);

    inline bool IsMatrix4x3() const { return isMatrix4x3; }
    inline int Count() const { return count; }

private:
    int count = 0;
    bool isMatrix4x3 = false;
    bool isParticle = false;
    InstancingBufferDataGL;
    
    Gfx::Buffer buffer = Gfx::InvalidID;
};

}