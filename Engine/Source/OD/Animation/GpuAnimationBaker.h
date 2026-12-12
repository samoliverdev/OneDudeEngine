#pragma once

#include "OD/Defines.h"
#include "OD/Core/Resource.h"
#include "OD/Animation/Clip.h"

namespace OD{

class Skeleton;
class Texture2D;

class OD_API GpuAnimationBaker{
public:
    static constexpr unsigned int DefaultTextureWidth = 512;

    // Chapter 15 layout: position, rotation and scale rows per joint.
    static Ref<Texture2D> Bake(Skeleton& skeleton, Clip& clip,
        unsigned int textureWidth = DefaultTextureWidth);

    // Three rows of the final affine skinning matrix per joint.
    static Ref<Texture2D> BakeSkinMatrices(Skeleton& skeleton, Clip& clip,
        unsigned int textureWidth = DefaultTextureWidth);
    // Slot i occupies columns [i * framesPerClip, (i + 1) * framesPerClip).
    static Ref<Texture2D> BakeSkinMatrixAtlas(Skeleton& skeleton, const std::vector<Clip*>& clips,
        unsigned int framesPerClip = DefaultTextureWidth);
    static float GetBakedFrameTime(Clip& clip, unsigned int frame, unsigned int textureWidth);
};

}
