#pragma once
#include "Clip.h"
#include "OD/Core/Instrumentor.h"
#include <cstring>
#include <cstdlib>

namespace OD{

template<typename TRACK>
TClip<TRACK>::TClip(){
    name = "No name given";
    startTime = 0;
    endTime = 0;
    looping = true;
}

template<typename TRACK>
unsigned int TClip<TRACK>::GetIdAtIndex(unsigned int index){ 
    return tracks[index].GetId(); 
}

template<typename TRACK>
void TClip<TRACK>::SetIdAtIndex(unsigned int index, unsigned int id){ 
    return tracks[index].SetId(id); 
}

template<typename TRACK>
unsigned int TClip<TRACK>::Size(){ 
    return (unsigned int)tracks.size(); 
}

template<typename TRACK>
float TClip<TRACK>::Sample(Pose& outPose, float time, int rootMotionIndex, Vector3 rootMotionPosMask, Transform* outRootDelta){
    OD_CAPTURE_PROFILE_SCOPE("Clip::Sample");
    if(GetDuration() == 0) return 0;

    time = AdjustTimeToFitRange(time);
    constexpr bool sharedFramesEnabled = true;
    const bool useSharedFrame = sharedFramesEnabled && sharedFrameTrack >= 0;
    const LinearFrameSample frame = useSharedFrame
        ? tracks[sharedFrameTrack].GetLinearFrameSample(time, looping)
        : LinearFrameSample{};

    Vector3 motionPosMask = {
        1.0f - rootMotionPosMask.x,
        1.0f - rootMotionPosMask.y,
        1.0f - rootMotionPosMask.z
    };

    unsigned int size = tracks.size();
    for(unsigned int i = 0; i < size; ++i){
        unsigned int j = tracks[i].GetId();
        Transform local = outPose.GetLocalTransform(j);
        Transform animated = useSharedFrame ? tracks[i].SampleLinearFrame(local, frame, time, looping)
                                            : tracks[i].Sample(local, time, looping);

        //Used to ignore RootMotion 
        if(i == rootMotionIndex && hasRootMotion){
            Vector3 animatedPos = animated.Position();

            if(outRootDelta != nullptr){
                Vector3 newPos2 = {
                    rootMotionPosMask.x*animatedPos.x, 
                    rootMotionPosMask.y*animatedPos.y, 
                    rootMotionPosMask.z*animatedPos.z
                };
                (*outRootDelta) = newPos2;
            }

            Vector3 newPos = {
                motionPosMask.x*animatedPos.x, 
                motionPosMask.y*animatedPos.y, 
                motionPosMask.z*animatedPos.z
            };
            animated.Position(newPos);

            //animated.Rotation(Quaternion::Identity()); // optional
        }

        outPose.SetLocalTransform(j, animated);
    }

    return time;
}

template<typename TRACK>
Transform TClip<TRACK>::SampleRootMotion(Pose& restPose, float adjustedTime, int index, Vector3 mask){
    Transform root;
    if(hasRootMotion && GetDuration() > 0 && index >= 0 && size_t(index) < tracks.size()){
        auto& track = tracks[index];
        Transform local = restPose.GetLocalTransform(track.GetId());
        root.Position(track.Sample(local, adjustedTime, looping).Position() * mask);
    }
    return root;
}

template<typename TRACK>
TRACK& TClip<TRACK>::operator[](unsigned int joint){
    sharedFrameTrack = -1;
    /*if(_tracks.size() < joint+1){
        _tracks.resize(joint+1);
    }
    _tracks[joint].SetId(joint);
    return _tracks[joint];*/

    for(unsigned int i = 0, size = (unsigned int)tracks.size(); i < size; ++i) {
        if(tracks[i].GetId() == joint){
            return tracks[i];
        }
    }

    tracks.push_back(TRACK());
    tracks[tracks.size() - 1].SetId(joint);
    return tracks[tracks.size() - 1];
}

template<typename TRACK>
void TClip<TRACK>::RecalculateDuration(){
    startTime = 0.0f;
    endTime = 0.0f;
    bool startSet = false;
    bool endSet = false;
    unsigned int tracksSize = (unsigned int)tracks.size();
    for(unsigned int i = 0; i < tracksSize; ++i){
        if(tracks[i].IsValid()){
            float trackStartTime = tracks[i].GetStartTime();
            float trackEndTime = tracks[i].GetEndTime();

            if(trackStartTime < startTime || !startSet){
                startTime = trackStartTime;
                startSet = true;
            }

            if(trackEndTime > endTime || !endSet){
                endTime = trackEndTime;
                endSet = true;
            }
        }
    }
    PrepareSharedFrameLookup();
}

template<typename TRACK>
void TClip<TRACK>::PrepareSharedFrameLookup(){
    sharedFrameTrack = -1;
    std::vector<float> times;
    int representative = -1;
    for(size_t i = 0; i < tracks.size(); ++i){
        if(!tracks[i].MatchUniformTimeline(times)) return;
        if(representative < 0 && !times.empty()) representative = static_cast<int>(i);
    }
    sharedFrameTrack = representative;
}

template<typename TRACK>
std::string& TClip<TRACK>::GetName(){ 
    return name; 
}

template<typename TRACK>
void TClip<TRACK>::SetName(const std::string& inNewName){ 
    name = inNewName; 
}

template<typename TRACK>
char* TClip<TRACK>::GetTag(){
    return tag;
}

template<typename TRACK>
void TClip<TRACK>::SetTag(const char* newTag){
    if(!newTag){
        tag[0] = '\0';
        return;
    }

#if defined(_MSC_VER)
    strncpy_s(tag, sizeof(tag), newTag, _TRUNCATE);
#else
    std::strncpy(tag, newTag, sizeof(tag) - 1);
    tag[sizeof(tag) - 1] = '\0';
#endif
}

template<typename TRACK>
float TClip<TRACK>::GetDuration(){ 
    return endTime - startTime; 
}

template<typename TRACK>
float TClip<TRACK>::GetStartTime(){ 
    return startTime; 
}

template<typename TRACK>
float TClip<TRACK>::GetEndTime(){ 
    return endTime; 
}

template<typename TRACK>
bool TClip<TRACK>::GetLooping(){ 
    return looping; 
}

template<typename TRACK>
void TClip<TRACK>::SetLooping(bool inLooping){ 
    looping = inLooping; 
}

template<typename TRACK>
bool TClip<TRACK>::GetHasRootMotion(){
    return hasRootMotion;
}

template<typename TRACK>
void TClip<TRACK>::SetHasRootMotion(bool v){
    hasRootMotion = v;
}

template<typename TRACK>
float TClip<TRACK>::AdjustTimeToFitRange(float inTime){
    if(looping) {
        float duration = endTime - startTime;
        if(duration <= 0) return 0.0f;
        
        inTime = fmodf(inTime - startTime, endTime - startTime);
        if(inTime < 0.0f){
            inTime += endTime - startTime;
        }
        inTime = inTime + startTime;
    } else {
        if(inTime < startTime){
            inTime = startTime;
        }
        if(inTime > endTime){
            inTime = endTime;
        }
    }
    return inTime;
}

}
