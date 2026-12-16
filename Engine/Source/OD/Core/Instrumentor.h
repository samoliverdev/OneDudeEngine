#pragma once
#include "OD/Defines.h"
#include <string>
#include <chrono>
#include <thread>
#include <functional>
#include <filesystem>
#include <vector>

namespace OD{

struct OD_API ProfileResult{
    long long start, end;
    uint32_t threadID;
    int parent = -1;
    const char* name;
};

struct OD_API GpuProfileResult{
    double time;
    int parent = -1;
    const char* name;
};

class OD_API Instrumentor{
    friend class InstrumentationTimer;
public:
    static void BeginLoop();
    static void EndLoop();

    static const std::vector<ProfileResult>& Results();
    static const std::vector<GpuProfileResult>& ResultsGpu();

    // Start on the application thread. The first frame starts after warmup.
    static bool CaptureCpuProfile(const std::filesystem::path& path, unsigned int frames,
                                  unsigned int warmup, std::function<void(bool)> completed);
};

class OD_API CaptureProfileTimer{
public:
    explicit CaptureProfileTimer(const char* name);
    ~CaptureProfileTimer();
    CaptureProfileTimer(const CaptureProfileTimer&) = delete;
    CaptureProfileTimer& operator=(const CaptureProfileTimer&) = delete;

private:
    std::chrono::steady_clock::time_point start;
    const char* name;
};

class OD_API InstrumentationTimer{
public:
    InstrumentationTimer(const char* _name);
    ~InstrumentationTimer();
    void Stop();
private:
    std::chrono::time_point<std::chrono::high_resolution_clock> startTimepoint;
    int index;
    const char* name;
    bool stopped = false;
};

class OD_API SimpleTimer{
public:
    SimpleTimer(std::function<void(float)> _onStop);
    ~SimpleTimer();
    void Stop();
private:
    std::function<void(float)> onStop;
    std::chrono::time_point<std::chrono::high_resolution_clock> startTimepoint;
    bool stopped = false;
};

class OD_API GpuInstrumentationTimer{
public:
    GpuInstrumentationTimer(const char* _name);
    ~GpuInstrumentationTimer();
    void Stop();
private:
    int index;
    const char* name;
    bool stopped = false;
};

}

#if OD_PROFILE
    #define OD_PROFILE_SCOPE(name) ::OD::InstrumentationTimer timer##__LINE__(name);
    #define OD_PROFILE_FUNCTION() OD_PROFILE_SCOPE(__FUNCSIG__)
    #define OD_LOG_PROFILE(name) ::OD::SimpleTimer timer##__LINE__([](float duration){ LogWarning("{}: {:.3f}.ms", name, duration);})
    #define OD_LOG_PROFILE2(name, str) ::OD::SimpleTimer timer##__LINE__([](float duration){ LogWarning("{}: {:.3f}.ms", str, duration);})

    #define OD_GPU_PROFILE_SCOPE(name) ::OD::GpuInstrumentationTimer gpuTimer##__LINE__(name);
    #define OD_CAPTURE_PROFILE_SCOPE(name) ::OD::CaptureProfileTimer captureTimer##__LINE__(name);
#else
    #define OD_PROFILE_SCOPE(name)
    #define OD_PROFILE_FUNCTION()
    #define OD_LOG_PROFILE(name)
    #define OD_LOG_PROFILE2(name, str)
    #define OD_CAPTURE_PROFILE_SCOPE(name)
#endif
