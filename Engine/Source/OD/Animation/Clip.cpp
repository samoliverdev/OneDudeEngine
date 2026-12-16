#include "OD/pch.h"
#include "Clip.h"
#include <algorithm>
#include <cmath>

namespace OD{

FastClip OptimizeClip(Clip& input){
	FastClip result;

	result.SetName(input.GetName());
	result.SetLooping(input.GetLooping());
	unsigned int size = input.Size();
	for(unsigned int i = 0; i < size; ++i) {
		unsigned int joint = input.GetIdAtIndex(i);
		result[joint] = OptimizeTransformTrack(input[joint]);
	}
	result.RecalculateDuration();

	return result;
}

BakedClip::BakedClip(const Clip& input, unsigned int sampleRate)
    : Clip(input), sampleRate(sampleRate){
    Bake();
}

BakedClip BakeClip(const Clip& input, unsigned int sampleRate){
    return BakedClip(input, sampleRate);
}

void BakedClip::Bake(){
    samples.clear();
    joints.clear();
    const float duration = GetDuration();
    if(duration <= 0.0f || !std::isfinite(duration) || tracks.empty() || sampleRate == 0) return;

    const double intervals = std::ceil(double(duration) * sampleRate);
    if(intervals >= double(samples.max_size() / tracks.size())) return;
    frameIntervals = static_cast<size_t>(intervals);
    framesPerSecond = static_cast<float>(intervals / duration);
    if(!std::isfinite(framesPerSecond)) return;
    bakedLooping = GetLooping();

    joints.reserve(tracks.size());
    for(auto& track : tracks){
        unsigned char channels = 0;
        if(track.GetPositionTrack().Size() > 1) channels |= Position;
        if(track.GetRotationTrack().Size() > 1) channels |= Rotation;
        if(track.GetScaleTrack().Size() > 1) channels |= Scale;
        joints.push_back({track.GetId(), channels});
    }

    samples.reserve((frameIntervals + 1) * joints.size());
    const Transform reference(Vector3(0.0f));
    for(size_t frame = 0; frame <= frameIntervals; ++frame){
        float time = GetStartTime() + duration * static_cast<float>(double(frame) / frameIntervals);
        if(frame == frameIntervals) time = bakedLooping ? GetStartTime() : GetEndTime();
        for(auto& track : tracks){
            samples.push_back(track.Sample(reference, time, bakedLooping));
        }
    }
}

const Transform* BakedClip::GetFrame(float adjustedTime) const{
    if(samples.empty() || !std::isfinite(adjustedTime)) return nullptr;
    const double frame = double(adjustedTime - startTime) * framesPerSecond + 0.5;
    const size_t index = static_cast<size_t>(std::clamp(frame, 0.0, double(frameIntervals)));
    return samples.data() + index * joints.size();
}

float BakedClip::Sample(Pose& outPose, float time, int rootMotionIndex,
    Vector3 rootMotionPosMask, Transform* outDelta){
    OD_CAPTURE_PROFILE_SCOPE("BakedClip::Sample");
    if(samples.empty() || bakedLooping != GetLooping()){
        return Clip::Sample(outPose, time, rootMotionIndex, rootMotionPosMask, outDelta);
    }

    time = AdjustTimeToFitRange(time);
    const Transform* frame = GetFrame(time);
    if(!frame) return time;
    for(size_t i = 0; i < joints.size(); ++i){
        const auto& joint = joints[i];
        const bool extractRoot = GetHasRootMotion() && i == static_cast<size_t>(rootMotionIndex);
        Transform& local = outPose.GetLocalTransform2(joint.joint);
        if(joint.channels == All && !extractRoot){
            local = frame[i];
            continue;
        }
        if(joint.channels & Position) local.Position(frame[i].Position());
        if(joint.channels & Rotation) local.Rotation(frame[i].Rotation());
        if(joint.channels & Scale) local.Scale(frame[i].Scale());
        if(extractRoot){
            const Vector3 position = local.Position();
            if(outDelta) *outDelta = Transform(position * rootMotionPosMask);
            local.Position(position * (Vector3(1.0f) - rootMotionPosMask));
        }
    }
    return time;
}

Transform BakedClip::SampleRootMotion(Pose& restPose, float adjustedTime, int index, Vector3 mask){
    if(samples.empty() || bakedLooping != GetLooping()){
        return Clip::SampleRootMotion(restPose, adjustedTime, index, mask);
    }

    Transform root;
    const Transform* frame = GetFrame(adjustedTime);
    if(frame && GetHasRootMotion() && index >= 0 && static_cast<size_t>(index) < joints.size()){
        const auto& joint = joints[index];
        const Vector3 position = (joint.channels & Position) ? frame[index].Position()
            : restPose.GetLocalTransform(joint.joint).Position();
        root.Position(position * mask);
    }
    return root;
}

TransformTrack& BakedClip::operator[](unsigned int joint){
    samples.clear();
    return Clip::operator[](joint);
}

void BakedClip::SetIdAtIndex(unsigned int index, unsigned int id){
    Clip::SetIdAtIndex(index, id);
    if(!samples.empty()) joints[index].joint = id;
}

void BakedClip::RecalculateDuration(){
    Clip::RecalculateDuration();
    Bake();
}

void BakedClip::SetLooping(bool inLooping){
    if(GetLooping() == inLooping) return;
    Clip::SetLooping(inLooping);
    if(!samples.empty()) Bake();
}

}
