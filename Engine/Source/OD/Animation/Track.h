#pragma once
#include "OD/Defines.h"
#include "OD/Core/Math.h"
#include "Frame.h"
#include "Interpolation.h"
#include <vector>

namespace OD{

struct LinearFrameSample{
    int index = -1;
    float weight = 0.0f;
    float startTime = 0.0f;
    float endTime = 0.0f;
    float keyTime = 0.0f;
    float nextKeyTime = 0.0f;
};

template<typename T, int N>
class Track{
public: 
    Track();
    
    void Resize(unsigned int size);
    unsigned int Size();
    Interpolation GetInterpolation();
    void SetInterpolation(Interpolation interp);
    float GetStartTime();
    float GetEndTime();

    T Sample(float time, bool looping);
    void PrepareUniformFrameLookup();
    bool MatchUniformTimeline(std::vector<float>& times) const;
    LinearFrameSample GetLinearFrameSample(float time, bool looping);
    T SampleLinearFrame(LinearFrameSample sample);
    T SampleSharedLinearFrame(const LinearFrameSample& sample, float time, bool looping);

    Frame<N>& operator[](unsigned int index);

    template <class Archive>
    void serialize(Archive& ar){
        ar(frames);
        ar(interpolation);
        if constexpr(Archive::is_loading::value) PrepareUniformFrameLookup();
    }

protected:
    std::vector<Frame<N>> frames;
    Interpolation interpolation;

private:
    float inverseFrameStep = 0.0f;

protected:
    T SampleConstant(float t, bool looping);
    T SampleLinear(float time, bool looping);
    T SampleCubic(float time, bool looping);

    T Hermite(float t, const T& p1, const T& s1, const T& _p2, const T& s2);

    virtual int FrameIndex(float time, bool looping);

    float AdjustTimeToFitTrack(float time, bool looping);

    T Cast(float* value); // Will be specialized
};

typedef Track<float, 1> ScalarTrack;
typedef Track<Vector3, 3> VectorTrack;
typedef Track<Quaternion, 4> QuaternionTrack;

template<typename T, int N>
class FastTrack: public Track<T, N>{
public:
    void UpdateIndexLookupTable();

protected:
    std::vector<unsigned int> sampledFrames;
    virtual int FrameIndex(float time, bool looping);
};

/*template class FastTrack<float, 1>;
template class FastTrack<Vector3, 3>;
template class FastTrack<Quaternion, 4>;*/

typedef FastTrack<float, 1> FastScalarTrack;
typedef FastTrack<Vector3, 3> FastVectorTrack;
typedef FastTrack<Quaternion, 4> FastQuaternionTrack;

template<typename T, int N>
FastTrack<T, N> OptimizeTrack(Track<T, N>& input);

template FastTrack<float, 1> OptimizeTrack(Track<float, 1>& input);
template FastTrack<Vector3, 3> OptimizeTrack(Track<Vector3, 3>& input);
template FastTrack<Quaternion, 4> OptimizeTrack(Track<Quaternion, 4>& input);

}

#include "Track.inl"
