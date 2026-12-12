#include <gtest/gtest.h>
#include "OD/Animation/GpuAnimator.h"

namespace OD{
namespace {
Clip MakePlaybackClip(float start, float end){
    Clip clip;
    auto& track = clip[0].GetPositionTrack();
    track.Resize(2);
    track[0].time = start;
    track[1].time = end;
    clip.RecalculateDuration();
    return clip;
}

TEST(GpuAnimator, CrossFadeAdvancesBothClocksAndReturnsToOneFrame){
    auto idle = MakePlaybackClip(1, 2);
    auto walk = MakePlaybackClip(0, 2);
    GpuAnimator animator;
    animator.Play(&idle, 9);
    animator.SetTime(1.75f);
    EXPECT_EQ(animator.GetPerInstanceData(), Vector4(6, 6, 0, 0));
    animator.CrossFade(&walk, 0.5f, 1);
    animator.Update(0.25f);
    EXPECT_EQ(animator.GetPerInstanceData(), Vector4(0, 10, 0.5f, 0));
    animator.Update(0.25f);
    EXPECT_EQ(animator.GetPerInstanceData(), Vector4(11, 11, 0, 0));
    animator.CrossFade(&idle, 0, 0);
    EXPECT_EQ(animator.GetPerInstanceData(), Vector4(0, 0, 0, 0));
}

TEST(GpuAnimator, ReversePreservesBothFramesAndComplementaryWeight){
    auto idle = MakePlaybackClip(0, 1);
    auto walk = MakePlaybackClip(0, 2);
    GpuAnimator animator;
    animator.Play(&idle, 9);
    animator.CrossFade(&walk, 1, 1);
    animator.Update(0.25f);
    EXPECT_EQ(animator.GetPerInstanceData(), Vector4(2, 10, 0.25f, 0));
    animator.CrossFade(&idle, 1, 0);
    EXPECT_EQ(animator.GetPerInstanceData(), Vector4(10, 2, 0.75f, 0));
    animator.Update(0.25f);
    EXPECT_EQ(animator.GetPerInstanceData(), Vector4(4, 4, 0, 0));
}
}
}
