#include "OD/pch.h"
#include "CrossFadeController.h"
#include "Blending.h"
#include "OD/Core/Application.h"

namespace OD{

CrossFadeController::CrossFadeController(){
    clip = nullptr;
    time = 0.0f;
    wasSkeletonSet = false;
}

CrossFadeController::CrossFadeController(Skeleton& inSkeleton){
    clip = nullptr;
    time = 0.0f;
    SetSkeleton(inSkeleton);
}

void CrossFadeController::SetSkeleton(Skeleton& inSkeleton){
    skeleton = inSkeleton;
    pose = skeleton.GetRestPose();
    wasSkeletonSet = true;
}

float CrossFadeController::GetCurrentNormalizedTime(){
    ClipT* cur = GetCurrentClip();
    if(cur == nullptr) return time;

    return math::clamp<float>(time / cur->GetDuration(), 0.0f, 1.0f);
}

void CrossFadeController::Play(ClipT* target){
    if(target == nullptr){
        targets.clear();
        clip = nullptr;
        time = 0;
        return;
    }

    targets.clear();
    clip = target;
    pose = skeleton.GetRestPose();
    time = target->GetStartTime();
}

void CrossFadeController::FadeTo(ClipT* target, float fadeTime){
    Assert(target != nullptr);
    if(clip == 0){
        Play(target);
        return;
    }

    if(targets.size() >= 1){
        if(targets[targets.size()-1].clip == target) return;
    } else {
        if(clip == target) return;
    }

    targets.push_back(CrossFadeTarget(target, skeleton.GetRestPose(), fadeTime));
}

// Expereimenta, To Avoid Flicking
void CrossFadeController::FadeTo2(ClipT* target, float fadeTime) {
    if(!wasSkeletonSet || target == nullptr) return;

    float currentTime = internalTime; // Use your engine’s time
    if(target == lastFadeTarget && (currentTime - lastFadeTime < fadeDebounce))
        return;

    // Already fading toward same target
    if(!targets.empty()) {
        if(targets.back().clip == target) return;
    }

    if(clip == target && targets.empty()) return;

    // Log fade request
    lastFadeTime = currentTime;
    lastFadeTarget = target;

    targets.push_back(CrossFadeTarget(target, skeleton.GetRestPose(), fadeTime));
}

void CrossFadeController::Update(float dt){
    Update(dt, true);
}

bool CrossFadeController::FinishesClip(float dt) const{
    if(!stopNoLoopAnim || !clip) return false;
    for(const auto& target: targets){
        if(target.elapsed >= target.duration)
            return !target.clip->GetLooping() && target.time + dt >= target.clip->GetEndTime();
    }
    return !clip->GetLooping() && time + dt >= clip->GetEndTime();
}

void CrossFadeController::Update(float dt, bool samplePose){
    OD_CAPTURE_PROFILE_SCOPE("CrossFadeController::Update");
    internalTime += dt;
    if(clip == nullptr || !wasSkeletonSet) return;

    unsigned int numTargets = targets.size();
    for(unsigned int i = 0; i < numTargets; i++){
        if(targets[i].elapsed >= targets[i].duration){
            clip = targets[i].clip;
            time = targets[i].time;
            targets.erase(targets.begin() + i);
            break;
        }
    }

    /*if(clipChanged){//TODO: Maybe i need to implement this
        hasPrevRoot = false;
    }*/

    numTargets = targets.size();
    Transform currRoot;
    if(samplePose){
        {
            OD_CAPTURE_PROFILE_SCOPE("CrossFadeController::CopyRestPose");
            pose = skeleton.GetRestPose();
        }
        time = clip->Sample(pose, time + dt, rootMotionIndex, rootMotionPosMask, &currRoot);
    } else {
        time = clip->AdjustTimeToFitRange(time + dt);
        currRoot = clip->SampleRootMotion(skeleton.GetRestPose(), time, rootMotionIndex, rootMotionPosMask);
    }

    float newTime = time;
    bool looped = clip->GetLooping() && newTime < prevTime; // wrapped end → start
    prevTime = newTime;

    if(!hasPrevRoot || looped){
        frameDelta = Transform();
        prevRoot = currRoot;
        hasPrevRoot = true;
    } else {
        frameDelta = Transform::Combine(Transform::Inverse(prevRoot), currRoot);
        prevRoot = currRoot;
    }

    for(unsigned int i = 0; i < numTargets; i++){
        CrossFadeTarget& target = targets[i];
        target.elapsed += dt;
        if(!samplePose){
            target.time = target.clip->AdjustTimeToFitRange(target.time + dt);
            continue;
        }
        target.time = target.clip->Sample(target.pose, target.time + dt, rootMotionIndex, rootMotionPosMask);
        float t = target.elapsed / target.duration;
        if(t > 1.0f){ t = 1.0f; }
        Blend(pose, pose, target.pose, t, -1);
    }

    if(stopNoLoopAnim && clip->GetLooping() == false && time >= clip->GetEndTime()){
        clip = nullptr;
    }
}

void CrossFadeController::Update(float dt, Pose& pose){
    Assert(false && "To Update!!!");
    if(clip == 0 || !wasSkeletonSet) return;

    unsigned int numTargets = targets.size();
    for(unsigned int i = 0; i < numTargets; i++){
        if(targets[i].elapsed >= targets[i].duration){
            clip = targets[i].clip;
            time = targets[i].time;
            pose = targets[i].pose;
            targets.erase(targets.begin() + i);
            break;
        }
    }

    numTargets = targets.size();
    pose = skeleton.GetRestPose();
    time = clip->Sample(pose, time + dt, rootMotionIndex, rootMotionPosMask, &frameDelta);

    for(unsigned int i = 0; i < numTargets; i++){
        CrossFadeTarget& target = targets[i];
        target.time = target.clip->Sample(target.pose, target.time + dt, rootMotionIndex, rootMotionPosMask);
        target.elapsed += dt;
        float t = target.elapsed / target.duration;
        if(t > 1.0f){ t = 1.0f; }
        Blend(pose, pose, target.pose, t, -1);
    }
}

Pose& CrossFadeController::GetCurrentPose(){
    return pose;
}

ClipT* CrossFadeController::GetCurrentClip(){
    return clip;
}

bool CrossFadeController::IsInTransition(){
    return targets.size() > 1;
}

bool CrossFadeController::WillOrPlay(ClipT* target){
    if(clip == target) return true;

    for(auto& i: targets){
        if(i.clip == target) return true;
    }

    return false;
}

bool CrossFadeController::WillOrPlayByTag(const char* tag){
    if(clip != nullptr && std::strcmp(clip->GetTag(), tag) == 0) return true;

    for(auto& i: targets){
        if(i.clip != nullptr && std::strcmp(i.clip->GetTag(), tag) == 0) return true;
    }

    return false;
}

}