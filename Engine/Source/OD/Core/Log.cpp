#include "OD/pch.h"
#include "Log.h"
#include <cstdarg>
#include <spdlog/spdlog.h>
#include <spdlog/sinks/base_sink.h>
#include <spdlog/sinks/stdout_color_sinks.h>
#include <spdlog/sinks/basic_file_sink.h>
#include <concurrentqueue.h>

#define STB_SPRINTF_IMPLEMENTATION
#include <stb/stb_sprintf.h>

namespace OD{
 
static std::shared_ptr<spdlog::logger> logger;
moodycamel::ConcurrentQueue<Log::LogEntry> logQueue;
std::vector<Log::LogEntry> entries;
constexpr size_t MaxLogCount = 2000;

class LogQueueSink final : public spdlog::sinks::base_sink<std::mutex>{
protected:
    void sink_it_(const spdlog::details::log_msg& msg) override{
        Log::LogEntry e;
        e.message = std::string(msg.payload.data(), msg.payload.size());

        switch(msg.level){
            case spdlog::level::warn:     e.level = Log::Level::Warning; break;
            case spdlog::level::err:      e.level = Log::Level::Error;   break;
            case spdlog::level::critical: e.level = Log::Level::Fatal;   break;
            default:                      e.level = Log::Level::Info;    break;
        }

        logQueue.enqueue(std::move(e));
    }

    void flush_() override {}
};

void Log::Init(){
    //std::printf("--------------Log Init--------------\n");
    std::vector<spdlog::sink_ptr> sinks;

    #ifdef FINAL_BUILD
    //sinks.push_back(std::make_shared<spdlog::sinks::stdout_color_sink_mt>());
    sinks.push_back(std::make_shared<spdlog::sinks::basic_file_sink_mt>("Engine.log", true));
    #else
    sinks.push_back(std::make_shared<spdlog::sinks::stdout_color_sink_mt>());
    sinks.push_back(std::make_shared<spdlog::sinks::basic_file_sink_mt>("Engine.log", true));
    sinks.push_back(std::make_shared<LogQueueSink>());
    #endif

    logger = std::make_shared<spdlog::logger>("ENGINE", sinks.begin(), sinks.end());
    spdlog::register_logger(logger);

    logger->set_level(spdlog::level::trace);
    logger->set_pattern("[%H:%M:%S] [%^%l%$] %v");
}

void Log::Shutdown(){
    logger.reset();
    spdlog::shutdown();
}

void Log::Write(Level level, const char* format, ...){
    if(!logger) return;

    spdlog::level::level_enum severity;
    switch(level){
        case Level::Info:    severity = spdlog::level::info; break;
        case Level::Warning: severity = spdlog::level::warn; break;
        case Level::Error:   severity = spdlog::level::err; break;
        case Level::Fatal:   severity = spdlog::level::critical; break;
        default: return;
    }
    if(!logger->should_log(severity)) return;

    char buffer[4096];
    va_list args;
    va_start(args, format);
    const int length = stbsp_vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    if(length < 0) return;

    if(static_cast<size_t>(length) < sizeof(buffer)){
        logger->log(severity, spdlog::string_view_t(buffer, length));
        return;
    }

    // Keep oversized messages intact without allocating for ordinary logs.
    std::vector<char> message(static_cast<size_t>(length) + 1);
    va_start(args, format);
    stbsp_vsnprintf(message.data(), message.size(), format, args);
    va_end(args);
    logger->log(severity, spdlog::string_view_t(message.data(), length));
}

void Log::DrainQueue(){
    Log::LogEntry e;
    while(logQueue.try_dequeue(e)){
        if(entries.size() >= MaxLogCount) entries.erase(entries.begin());
        entries.emplace_back(std::move(e));
    }
}

const std::vector<Log::LogEntry>& Log::GetEntries(){
    return entries;
}

void Log::EntriesClear(){
    entries.clear();
}

}
