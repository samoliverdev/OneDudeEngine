#pragma once
#include "OD/Core/MathFwd.h"

namespace OD{

template<typename T, int N>
class Track;

template<typename T, int N>
class FastTrack;

template<typename VTRACK, typename QTRACK>
class TTransformTrack;

using ScalarTrack = Track<float, 1>;
using VectorTrack = Track<Vector3, 3>;
using QuaternionTrack = Track<Quaternion, 4>;
using FastScalarTrack = FastTrack<float, 1>;
using FastVectorTrack = FastTrack<Vector3, 3>;
using FastQuaternionTrack = FastTrack<Quaternion, 4>;

using TransformTrack = TTransformTrack<VectorTrack, QuaternionTrack>;
using FastTransformTrack = TTransformTrack<FastVectorTrack, FastQuaternionTrack>;

}
