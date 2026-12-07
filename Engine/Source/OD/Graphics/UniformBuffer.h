#pragma once
#include "OD/Core/Resource.h"
#include "OD/Gfx/Gfx.h"
#include "OD/Platform/OpenGL/GL.h"
#include <vector>

namespace OD{

class OD_API UniformBuffer: public Resource{
    friend class Graphics;
    friend class OpenGLGraphicsDevice;
public:
    static Ref<UniformBuffer> Create(size_t size);

    UniformBuffer(size_t size);
    ~UniformBuffer();
    
    bool IsValid();
    void SetData(const void* data, size_t size, size_t offset = 0);

    // Keep a complete CPU payload for batched uploads. A direct UBO bind flushes it on demand.
    void StageData(const void* data, size_t size);
    const uint8_t* StagedData() const { return staged.empty() ? nullptr : staged.data(); }
    void FlushStagedData();

    uint64_t ContentRevision() const { return contentRevision; }
    size_t WrittenBytes() const { return writtenBytes; }
    size_t VRamUsage(){ return vramUsage; }

    //inline bool IsValid(){ return rendererId != 0; }
    //inline unsigned int RendererId(){ return rendererId; }
    //inline int GetBind(){ return bind; }
private:
    uint64_t contentRevision = 0;
    size_t writtenBytes = 0;
    size_t vramUsage;
    UniformBufferDataGL;
    //std::vector<uint8_t> cpuData;
    //unsigned int rendererId = 0;
    //int bind = 0;

    Gfx::Buffer buffer = Gfx::InvalidID;
    std::vector<uint8_t> staged;
    bool pendingUpload = false;
    void Upload(const void* data, size_t size, size_t offset);
};

}
