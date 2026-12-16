#pragma once
#include "Track.h"
#include <climits>
#include <cmath>

namespace OD{

template<>
inline float Track<float, 1>::Cast(float* value){
    return value[0];
}

template<>
inline Vector3 Track<Vector3, 3>::Cast(float* value){
    return Vector3(value[0], value[1], value[2]);
}

template<>
inline Quaternion Track<Quaternion, 4>::Cast(float* value){
    return Quaternion(value[0], value[1], value[2], value[3]);
}

namespace TrackHelpers{
    inline float Interpolate(float a, float b, float t){
        //return a;
        //t = math::clamp<float>(t, 0, 1);
        return math::mix(a, b, t);
    }

    inline Vector3 Interpolate(Vector3 a, Vector3 b, float t){
        //return a;
        //t = math::clamp<float>(t, 0, 1);
        return math::mix(a, b, t);
    }

    inline Quaternion Interpolate(Quaternion a, Quaternion b, float t){
        //return a;
        //return math::normalize(a);
        //return math::mix(a, b, t);
        return math::slerp(a, b, t);
        //return math::normalize(math::slerp(a, b, t));

        //t = math::clamp<float>(t, 0, 1);
        //Quaternion result = math::mix(a, b, t);
        //if(math::dot(a, b) < 0){
        //    result = math::lerp(a, -b, t);
        //}
        //return result;
        //return math::normalize(result);
    }

    inline float AdjustHermiteResult(float f){
        return f; 
    }

    inline Vector3 AdjustHermiteResult(const Vector3& v){
        return v; 
    }

    inline Quaternion AdjustHermiteResult(const Quaternion& q){
        return math::normalize(q); 
    }

    inline void Neighborhood(const float& a, float& b){}
    inline void Neighborhood(const Vector3& a, Vector3& b){}
    inline void Neighborhood(const Quaternion& a, Quaternion& b){
        /*if(dot(a, b) < 0){
            b = -b;
        }*/
    }
}

template<typename T, int N>
Track<T,N>::Track(){ 
    interpolation = Interpolation::Linear; 
}

template<typename T, int N>
void Track<T,N>::Resize(unsigned int size){ 
    inverseFrameStep = 0.0f;
    frames.resize(size); 
}

template<typename T, int N>
unsigned int Track<T,N>::Size(){ 
    return frames.size(); 
}

template<typename T, int N>
Interpolation Track<T,N>::GetInterpolation(){ 
    return interpolation; 
}

template<typename T, int N>
void Track<T,N>::SetInterpolation(Interpolation interp){ 
    inverseFrameStep = 0.0f;
    interpolation = interp; 
}

template<typename T, int N>
float Track<T,N>::GetStartTime(){ 
    return frames[0].time; 
}

template<typename T, int N>
float Track<T,N>::GetEndTime(){ 
    return frames[frames.size()-1].time; 
}

template<typename T, int N>
T Track<T,N>::Sample(float time, bool looping){
    if(interpolation == Interpolation::Constant){
        return SampleConstant(time, looping);
    } else if(interpolation == Interpolation::Linear){
        return SampleLinear(time, looping);
    }
    return SampleCubic(time, looping);
}

template<typename T, int N>
Frame<N>& Track<T,N>::operator[](unsigned int index){ 
    inverseFrameStep = 0.0f;
    return frames[index]; 
}

template<typename T, int N>
void Track<T,N>::PrepareUniformFrameLookup(){
    inverseFrameStep = 0.0f;
    if(interpolation != Interpolation::Linear || frames.size() < 3 ||
       frames.size() > static_cast<size_t>(INT_MAX)) return;

    const float start = frames.front().time;
    const float duration = frames.back().time - start;
    if(!std::isfinite(duration) || duration <= 0.0f) return;

    const float inverseStep = static_cast<float>(frames.size() - 1) / duration;
    if(!std::isfinite(inverseStep) || inverseStep <= 0.0f) return;

    for(size_t i = 1; i < frames.size(); ++i){
        const float frame = (frames[i].time - start) * inverseStep;
        if(!(frames[i].time > frames[i - 1].time) ||
           std::abs(frame - static_cast<float>(i)) > 0.001f) return;
    }
    inverseFrameStep = inverseStep;
}

template<typename T, int N>
bool Track<T,N>::MatchUniformTimeline(std::vector<float>& times) const{
    if(frames.size() <= 1) return true;
    if(inverseFrameStep == 0.0f) return false;
    if(times.empty()){
        times.reserve(frames.size());
        for(const auto& frame: frames) times.push_back(frame.time);
        return true;
    }
    if(times.size() != frames.size()) return false;
    for(size_t i = 0; i < times.size(); ++i){
        if(times[i] != frames[i].time) return false;
    }
    return true;
}

template<typename T, int N>
T Track<T,N>::SampleConstant(float t, bool looping){
    int frame = FrameIndex(t, looping);
    if(frame < 0 || frame >= (int)frames.size()){
        return T();
        //return Cast(&frames[0].value[0]);
    }

    return Cast(&frames[frame].value[0]);
}

template<typename T, int N>
T Track<T,N>::SampleLinear(float time, bool looping){
    return SampleLinearFrame(GetLinearFrameSample(time, looping));
}

template<typename T, int N>
LinearFrameSample Track<T,N>::GetLinearFrameSample(float time, bool looping){
    const int thisFrame = FrameIndex(time, looping);
    if(thisFrame < 0 || thisFrame >= (int)(frames.size() - 1)){
        return {};
    }
    
    int nextFrame = thisFrame + 1;

    float trackTime = AdjustTimeToFitTrack(time, looping);
    float frameDelta = frames[nextFrame].time - frames[thisFrame].time;
    if(frameDelta <= 0.0f){
        return {};
    }

    return {thisFrame, (trackTime - frames[thisFrame].time) / frameDelta,
            frames.front().time, frames.back().time, frames[thisFrame].time, frames[nextFrame].time};
}

template<typename T, int N>
T Track<T,N>::SampleLinearFrame(LinearFrameSample sample){
    if(sample.index < 0) return T();
    T start = Cast(frames[sample.index].value);
    T end = Cast(frames[sample.index + 1].value);
    return TrackHelpers::Interpolate(start, end, sample.weight);
}

template<typename T, int N>
T Track<T,N>::SampleSharedLinearFrame(const LinearFrameSample& sample, float time, bool looping){
    // An editable track reference can outlive the clip's timeline validation.
    if(inverseFrameStep == 0.0f || sample.index < 0 ||
       static_cast<size_t>(sample.index) + 1 >= frames.size() ||
       frames.front().time != sample.startTime || frames.back().time != sample.endTime ||
       frames[sample.index].time != sample.keyTime || frames[sample.index + 1].time != sample.nextKeyTime)
        return Sample(time, looping);
    return SampleLinearFrame(sample);
}

template<typename T, int N>
T Track<T,N>::SampleCubic(float time, bool looping){
    int thisFrame = FrameIndex(time, looping);
    if(thisFrame < 0 || thisFrame >= (int)(frames.size() - 1)) return T();

    int nextFrame = thisFrame + 1;

    float trackTime = AdjustTimeToFitTrack(time, looping);
    float frameDelta = frames[nextFrame].time - frames[thisFrame].time;
    if(frameDelta <= 0.0f) return T();
    
    float t = (trackTime - frames[thisFrame].time) / frameDelta;

    T point1 = Cast(&frames[thisFrame].value[0]);
    T slope1;// = mFrames[thisFrame].mOut * frameDelta;
    memcpy(&slope1, frames[thisFrame].out, N * sizeof(float));
    slope1 = slope1 * frameDelta;

    T point2 = Cast(&frames[nextFrame].value[0]);
    T slope2;// = mFrames[nextFrame].mIn[0] * frameDelta;
    memcpy(&slope2, frames[nextFrame].in, N * sizeof(float));
    slope2 = slope2 * frameDelta;

    return Hermite(t, point1, slope1, point2, slope2);
}

template<typename T, int N>
T Track<T,N>::Hermite(float t, const T& p1, const T& s1, const T& _p2, const T& s2){
    float tt = t * t;
    float ttt = tt * t;

    T p2 = _p2;
    TrackHelpers::Neighborhood(p1, p2);

    float h1 = 2.0f * ttt - 3.0f * tt + 1.0f;
    float h2 = -2.0f * ttt + 3.0f * tt;
    float h3 = ttt - 2.0f * tt + t;
    float h4 = ttt - tt;

    T result = p1 * h1 + p2 * h2 + s1 * h3 + s2 * h4;
    return TrackHelpers::AdjustHermiteResult(result);
}

template<typename T, int N>
int Track<T,N>::FrameIndex(float time, bool looping){
    unsigned int size = (unsigned int)frames.size();
    if(size <= 1) return -1;

    if(looping){
        float startTime = frames[0].time;
        float endTime = frames[size - 1].time;
        float duration = endTime - startTime;

        time = fmodf(time - startTime, endTime - startTime);
        if(time < 0.0f){
            time += endTime - startTime;
        }
        time = time + startTime;
    } else {
        if(time <= frames[0].time){
            return 0;
        }
        if(time >= frames[size - 2].time){
            return (int)size - 2;
        }
    }

    if(inverseFrameStep > 0.0f){
        const float frame = (time - frames.front().time) * inverseFrameStep;
        const int last = static_cast<int>(size) - 1;
        if(frame >= 0.0f){
            int index = frame >= static_cast<float>(last) ? last : static_cast<int>(frame);
            // The stored times decide which side of a key the sample belongs to.
            if(index > 0 && time < frames[index].time) --index;
            if(index < last && time >= frames[index + 1].time) ++index;
            if(time >= frames[index].time && (index == last || time < frames[index + 1].time)) return index;
        }
    }

    for(int i = (int)size -1; i >= 0; --i){
        if(time >= frames[i].time) return i;
    }
    
    return -1;
}

template<typename T, int N>
float Track<T,N>::AdjustTimeToFitTrack(float time, bool looping){
    unsigned int size = (unsigned int)frames.size();
    if(size <= 1) return 0.0f;

    float startTime = frames[0].time;
    float endTime = frames[size-1].time;
    float duration = endTime - startTime;
    
    if(duration <= 0.0f) return 0.0f;

    //return fmod(time, duration);

    if(looping){
        time = fmodf(time - startTime, endTime - startTime);
        // Match FrameIndex: an exact loop boundary belongs to the first key.
        if(time < 0.0f){
            time += endTime - startTime;
        }
        time = time + startTime;
    } else {
        if(time <= frames[0].time){
            time = startTime;
        }
        if(time >= frames[size-1].time){
            time = endTime;
        }
    }

    return time;
}

//-------------FastTrack------------

template<typename T, int N>
int FastTrack<T,N>::FrameIndex(float time, bool looping){
    /*std::vector<Frame<N>>& frames = this->frames;

    unsigned int size = (unsigned int)frames.size();
    if(size <= 1){ return -1; }

    if(looping){
        float startTime = frames[0].time;
        float endTime = frames[size - 1].time;
        float duration = endTime - startTime;
        while(time < startTime){ time += duration; }
        while(time > endTime){ time -= duration; }
        if(time == endTime){ time = startTime; }
    } else {
        if(time <= frames[0].time){
            return 0;
        }
        if(time >= frames[size - 2].time){
            return (int)size - 2;
        }
    }
    float duration = this->GetEndTime() - this->GetStartTime();
    unsigned int numSamples = 60 + (unsigned int)(duration * 60.0f);
    float t = time / duration;

    unsigned int index = (unsigned int)(t * (float)numSamples);
    if(index >= sampledFrames.size()){
        return -1;
    }
    return (int)sampledFrames[index];*/

    std::vector<Frame<N>>& _frames = this->frames;

	unsigned int size = (unsigned int)_frames.size();
	if (size <= 1) { return -1; }

	if (looping) {
		float startTime = _frames[0].time;
		float endTime = _frames[size - 1].time;
		float duration = endTime - startTime;
		time = fmodf(time - startTime, endTime - startTime);
		if (time < 0.0f) {
			time += endTime - startTime;
		}
		time = time + startTime;
	}
	else {
		if (time <= _frames[0].time) {
			return 0;
		}
		if (time >= _frames[size - 2].time) {
			return (int)size - 2;
		}
	}
	float duration = this->GetEndTime() - this->GetStartTime();
	unsigned int numSamples = 60 + (unsigned int)(duration * 60.0f);
	float t = time / duration;

	unsigned int index = (unsigned int)(t * (float)numSamples);
	if (index >= sampledFrames.size()) {
		return -1;
	}
	return (int)sampledFrames[index];
}

template<typename T, int N>
void FastTrack<T,N>::UpdateIndexLookupTable(){
    int numFrames = (int)this->frames.size();
    if(numFrames <= 1){
        return;
    }

    float duration = this->GetEndTime() - this->GetStartTime();
    unsigned int numSamples = 60 + (unsigned int)(duration * 60.0f);
    sampledFrames.resize(numSamples);
    for(unsigned int i = 0; i < numSamples; ++i) {
        float t = (float)i / (float)(numSamples - 1);
        float time = t * duration + this->GetStartTime();

        unsigned int frameIndex = 0;
        for (int j = numFrames - 1; j >= 0; --j) {
            if (time >= this->frames[j].time) {
                frameIndex = (unsigned int)j;
                if ((int)frameIndex >= numFrames - 2) {
                    frameIndex = numFrames - 2;
                }
                break;
            }
        }
        sampledFrames[i] = frameIndex;
    }
}

template<typename T, int N>
FastTrack<T, N> OptimizeTrack(Track<T, N>& input){
    FastTrack<T, N> result;

	result.SetInterpolation(input.GetInterpolation());
	unsigned int size = input.Size();
	result.Resize(size);
	for(unsigned int i = 0; i < size; ++i){
		result[i] = input[i];
	}
	result.UpdateIndexLookupTable();

	return result;
}

}
