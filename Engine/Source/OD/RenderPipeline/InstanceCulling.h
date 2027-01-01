#pragma once
#include "OD/Core/Ref.h"
#include "OD/Graphics/Culling.h"
#include <array>
#include <cstddef>

namespace OD {
class GraphicsDevice;
class ComputeBuffer;
class ComputeShader;
class ComputeTexture;

// Shared compute kernel for ECS and explicit batches. Candidates are
// (local instance slot, command index | optional skip-HiZ bit).
Ref<ComputeShader> CreateInstanceCullShader(GraphicsDevice* device);
void DispatchInstanceCull(GraphicsDevice* device, const Ref<ComputeShader>& shader,
    const Ref<ComputeBuffer>& instances, const Ref<ComputeBuffer>& candidates, const Ref<ComputeBuffer>& commands,
    const Ref<ComputeBuffer>& visible, size_t count, const std::array<Vector4, 6>& planes,
    const Ref<ComputeTexture>& depth, bool zeroToOne);
}
