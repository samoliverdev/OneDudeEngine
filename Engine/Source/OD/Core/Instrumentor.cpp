#include "OD/pch.h"
#include "Instrumentor.h"
#include "OD/Core/Application.h"
#include "OD/Graphics/Graphics.h"
#include <atomic>
#include <fstream>
#include <map>
#include <mutex>
#include <string_view>
#include <cereal/external/rapidjson/ostreamwrapper.h>
#include <cereal/external/rapidjson/writer.h>

namespace OD{

std::vector<ProfileResult> last;
std::vector<ProfileResult> results;
std::vector<int> nodesStack;

std::vector<GpuProfileResult> lastGpu;
std::vector<GpuProfileResult> resultsGpu;
std::vector<int> nodesStackGpu;

namespace{
struct ScopeStats{
    uint64_t calls = 0;
    uint64_t totalNs = 0;
    uint64_t maxNs = 0;
};

struct ThreadStats{
    std::mutex mutex;
    std::map<std::string_view, ScopeStats> scopes;
};

struct CapturedFrame{
    float deltaTimeSeconds;
    std::vector<ProfileResult> events;
    std::map<std::string_view, ScopeStats> detail;
};

struct CpuCapture{
    std::filesystem::path path;
    unsigned int frames;
    unsigned int warmup;
    unsigned int warmupRemaining;
    std::function<void(bool)> completed;
    std::vector<CapturedFrame> data;
};

std::unique_ptr<CpuCapture> capture;
std::atomic<bool> collecting{false};
std::mutex threadsMutex;
std::vector<std::weak_ptr<ThreadStats>> threads;

ThreadStats& GetThreadStats(){
    thread_local auto stats = [](){
        auto stats = std::make_shared<ThreadStats>();
        std::lock_guard lock(threadsMutex);
        threads.emplace_back(stats);
        return stats;
    }();
    return *stats;
}

CapturedFrame CaptureFrame(){
    CapturedFrame frame{Application::DeltaTime(), last, {}};
    std::lock_guard lock(threadsMutex);
    for(auto it = threads.begin(); it != threads.end();){
        auto thread = it->lock();
        if(!thread){
            it = threads.erase(it);
            continue;
        }
        std::lock_guard threadLock(thread->mutex);
        for(auto& [name, stats]: thread->scopes){
            if(stats.calls == 0) continue;
            auto& combined = frame.detail[name];
            combined.calls += stats.calls;
            combined.totalNs += stats.totalNs;
            combined.maxNs = std::max(combined.maxNs, stats.maxNs);
            stats = {};
        }
        ++it;
    }
    return frame;
}

bool WriteCapture(const CpuCapture& cpu){
    std::ofstream file(cpu.path, std::ios::binary | std::ios::trunc);
    if(!file) return false;
    CEREAL_RAPIDJSON_NAMESPACE::OStreamWrapper stream(file);
    CEREAL_RAPIDJSON_NAMESPACE::Writer<CEREAL_RAPIDJSON_NAMESPACE::OStreamWrapper> json(stream);
    json.StartObject();
    json.Key("schemaVersion"); json.Uint(1);
    json.Key("frameCount"); json.Uint(cpu.frames);
    json.Key("warmupFrames"); json.Uint(cpu.warmup);
    json.Key("frames"); json.StartArray();
    for(const auto& frame: cpu.data){
        json.StartObject();
        json.Key("deltaTimeSeconds"); json.Double(frame.deltaTimeSeconds);
        json.Key("events"); json.StartArray();
        const auto origin = frame.events.empty() ? 0 : frame.events.front().start;
        for(const auto& event: frame.events){
            json.StartObject();
            json.Key("name"); json.String(event.name);
            json.Key("startUs"); json.Int64(event.start - origin);
            json.Key("durationUs"); json.Int64(event.end - event.start);
            json.Key("parent"); json.Int(event.parent);
            json.Key("threadId"); json.Uint(event.threadID);
            json.EndObject();
        }
        json.EndArray();
        json.Key("detail"); json.StartObject();
        for(const auto& [name, stats]: frame.detail){
            json.Key(name.data(), static_cast<CEREAL_RAPIDJSON_NAMESPACE::SizeType>(name.size()));
            json.StartObject();
            json.Key("calls"); json.Uint64(stats.calls);
            json.Key("totalNs"); json.Uint64(stats.totalNs);
            json.Key("maxNs"); json.Uint64(stats.maxNs);
            json.EndObject();
        }
        json.EndObject();
        json.EndObject();
    }
    json.EndArray();
    json.EndObject();
    file.close();
    return file.good();
}
}

bool Instrumentor::CaptureCpuProfile(const std::filesystem::path& path, unsigned int frames,
                                      unsigned int warmup, std::function<void(bool)> completed){
    if(!OD_PROFILE || capture || path.empty() || frames == 0) return false;
    capture = std::make_unique<CpuCapture>(CpuCapture{path, frames, warmup, warmup, std::move(completed), {}});
    return true;
}

void Instrumentor::BeginLoop(){
    results.clear();
    nodesStack.clear();

    resultsGpu.clear();
    nodesStackGpu.clear();
    collecting.store(capture && capture->warmupRemaining == 0, std::memory_order_relaxed);
}

void Instrumentor::EndLoop(){
    last = results;

    lastGpu = resultsGpu;

    if(!capture) return;
    if(!collecting.exchange(false, std::memory_order_relaxed)){
        if(capture->warmupRemaining > 0) --capture->warmupRemaining;
        return;
    }
    capture->data.push_back(CaptureFrame());
    if(capture->data.size() == capture->frames){
        auto finished = std::move(capture);
        const bool saved = WriteCapture(*finished);
        if(finished->completed) finished->completed(saved);
    }
}

CaptureProfileTimer::CaptureProfileTimer(const char* scope)
    : name(collecting.load(std::memory_order_relaxed) ? scope : nullptr){
    if(name) start = std::chrono::steady_clock::now();
}

CaptureProfileTimer::~CaptureProfileTimer(){
    if(!name) return;
    const auto end = std::chrono::steady_clock::now();
    const auto duration = std::chrono::duration_cast<std::chrono::nanoseconds>(end - start).count();
    auto& thread = GetThreadStats();
    std::lock_guard lock(thread.mutex);
    auto& stats = thread.scopes[name];
    ++stats.calls;
    stats.totalNs += duration;
    stats.maxNs = std::max(stats.maxNs, static_cast<uint64_t>(duration));
}

const std::vector<ProfileResult>& Instrumentor::Results(){ return last; }
const std::vector<GpuProfileResult>& Instrumentor::ResultsGpu(){ return lastGpu; }

InstrumentationTimer::InstrumentationTimer(const char* _name): name(_name), stopped(false){
    startTimepoint = std::chrono::high_resolution_clock::now();

    results.push_back({
        0, 0, 0, nodesStack.empty() ? -1 : nodesStack[nodesStack.size()-1], _name
    });
    nodesStack.push_back(results.size()-1);
    index = results.size()-1;
}

InstrumentationTimer::~InstrumentationTimer(){
    if(!stopped) Stop();
}

void InstrumentationTimer::Stop(){
    auto endTimepoint = std::chrono::high_resolution_clock::now();

    long long start = std::chrono::time_point_cast<std::chrono::microseconds>(startTimepoint).time_since_epoch().count();
    long long end = std::chrono::time_point_cast<std::chrono::microseconds>(endTimepoint).time_since_epoch().count();

    uint32_t threadID = std::hash<std::thread::id>{}(std::this_thread::get_id());
    //Instrumentor::Get().WriteProfile({ _name, start, end, threadID });
    //Instrumentor::Get().WriteProfile({ name, start, end, threadID });

    results[index].start = start;
    results[index].end = end;
    results[index].threadID = threadID;
    nodesStack.pop_back();

    stopped = true;
}

GpuInstrumentationTimer::GpuInstrumentationTimer(const char* _name): name(_name), stopped(false){
    resultsGpu.push_back({
        0, nodesStackGpu.empty() ? -1 : nodesStackGpu[nodesStackGpu.size()-1], _name
    });
    nodesStackGpu.push_back(resultsGpu.size()-1);
    index = resultsGpu.size()-1;

    Graphics::BeginGPUTime();
}

GpuInstrumentationTimer::~GpuInstrumentationTimer(){
    if(!stopped) Stop();
}

void GpuInstrumentationTimer::Stop(){
    resultsGpu[index].time = Graphics::EndGPUTime();
    nodesStackGpu.pop_back();
    stopped = true;
}

SimpleTimer::SimpleTimer(std::function<void(float)> _onStop): onStop(_onStop), stopped(false){
    startTimepoint = std::chrono::high_resolution_clock::now();
}

SimpleTimer::~SimpleTimer(){
    if(!stopped) Stop();
}

void SimpleTimer::Stop(){
    auto endTimepoint = std::chrono::high_resolution_clock::now();

    long long start = std::chrono::time_point_cast<std::chrono::microseconds>(startTimepoint).time_since_epoch().count();
    long long end = std::chrono::time_point_cast<std::chrono::microseconds>(endTimepoint).time_since_epoch().count();

    uint32_t threadID = std::hash<std::thread::id>{}(std::this_thread::get_id());
    //Instrumentor::Get().WriteProfile({ _name, start, end, threadID });
    //Instrumentor::Get().WriteProfile({ name, start, end, threadID });
    
    float durration = (end - start) * 0.001f;
    onStop(durration);

    stopped = true;
}

}
