#pragma once
#include "OD/Core/Resource.h"

namespace OD {

class GraphicsDevice;

class OD_API ComputeTexture : public Resource {
    friend class OpenGLGraphicsDevice;
public:
    static Ref<ComputeTexture> Create(int width, int height, int mipLevels = 1);
    ComputeTexture(int width, int height, int mipLevels);
    ~ComputeTexture() override;
    bool IsValid() const { return valid; }

private:
    GraphicsDevice* owner = nullptr;
    bool valid = false;
    uint32_t glTexture = 0;
};

}
