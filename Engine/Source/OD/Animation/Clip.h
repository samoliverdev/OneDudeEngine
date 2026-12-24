#pragma once
#include "OD/Defines.h"
#include "TransfomTrack.h"
#include "Pose.h"
#include <vector>
#include <string>

namespace OD{

template<typename TRACK>
class TClip{
public:
    TClip();

    unsigned int GetIdAtIndex(unsigned int index);
    void SetIdAtIndex(unsigned int index, unsigned int id);
    unsigned int Size();

    float Sample(Pose& outPose, float time, int rootMotionIndex = -1, Vector3 rootMotionPosMask = {1, 1, 0}, Transform* outDelta = nullptr);
    float AdjustTimeToFitRange(float time);
    Transform SampleRootMotion(Pose& restPose, float adjustedTime, int index, Vector3 mask);

    TRACK& operator[](unsigned int joint);

    void RecalculateDuration();

    std::string& GetName();
    void SetName(const std::string& inNewName);
    char* GetTag();
    void SetTag(const char* tag);
    float GetDuration();
    float GetStartTime();
    float GetEndTime();
    bool GetLooping();
    void SetLooping(bool inLooping);
    bool GetHasRootMotion();
    void SetHasRootMotion(bool v);

    template <class Archive>
    void serialize(Archive& ar){
        ar(tracks);
        ar(name);
        ar(startTime);
        ar(endTime);
        ar(looping);
        if constexpr(Archive::is_loading::value) PrepareSharedFrameLookup();
    }

private:
    void PrepareSharedFrameLookup();
    int sharedFrameTrack = -1;

protected:
    std::vector<TRACK> tracks;
    std::string name;
    char tag[8] = "";
    float startTime;
    float endTime;
    bool looping;
    bool hasRootMotion = false;

};

typedef TClip<TransformTrack> Clip;
typedef TClip<FastTransformTrack> FastClip;

FastClip OD_API OptimizeClip(Clip& input);

class OD_API BakedClip : public Clip{
public:
    BakedClip() = default;
    explicit BakedClip(const Clip& input, unsigned int sampleRate = 30);

    float Sample(Pose& outPose, float time, int rootMotionIndex = -1,
        Vector3 rootMotionPosMask = {1, 1, 0}, Transform* outDelta = nullptr);
    Transform SampleRootMotion(Pose& restPose, float adjustedTime, int index, Vector3 mask);

    // Call RecalculateDuration after editing source tracks to rebuild the baked frames.
    TransformTrack& operator[](unsigned int joint);
    void SetIdAtIndex(unsigned int index, unsigned int id);
    void RecalculateDuration();
    void SetLooping(bool inLooping);

    template <class Archive>
    void serialize(Archive& ar){
        Clip::serialize(ar);
        if constexpr(Archive::is_loading::value) Bake();
    }

private:
    enum Channel : unsigned char { Position = 1, Rotation = 2, Scale = 4, All = 7 };
    struct JointChannels{
        unsigned int joint;
        unsigned char channels;
    };

    void Bake();
    const Transform* GetFrame(float adjustedTime) const;

    unsigned int sampleRate = 30;
    size_t frameIntervals = 0;
    float framesPerSecond = 0.0f;
    bool bakedLooping = false;
    std::vector<JointChannels> joints;
    AlignedVector<Transform> samples;
};

BakedClip OD_API BakeClip(const Clip& input, unsigned int sampleRate = 60);

#if 0 //defined(OD_USE_BAKED_CLIP) && OD_USE_BAKED_CLIP
    #define OptimizeClipT(arg) BakeClip(arg)
    using ClipT = BakedClip;
#else
    #define OptimizeClipT(arg) arg
    using ClipT = Clip;
#endif

}

#include "Clip.inl"
