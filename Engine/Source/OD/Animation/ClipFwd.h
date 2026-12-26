#pragma once
#include "OD/Defines.h"
#include "TrackFwd.h"

namespace OD{

template<typename TRACK>
class TClip;

using Clip = TClip<TransformTrack>;
using FastClip = TClip<FastTransformTrack>;
class OD_API BakedClip;

FastClip OD_API OptimizeClip(Clip& input);
BakedClip OD_API BakeClip(const Clip& input, unsigned int sampleRate = 60);

#if 0 //defined(OD_USE_BAKED_CLIP) && OD_USE_BAKED_CLIP
    #define OptimizeClipT(arg) BakeClip(arg)
    using ClipT = BakedClip;
#else
    #define OptimizeClipT(arg) arg
    using ClipT = Clip;
#endif

}
