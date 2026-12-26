#pragma once
#include "OD/Defines.h"
#include <string>
#include <vector>

namespace OD{

class OD_API Log{
    friend class Application;
public:
    enum class Level { Info, Warning, Error, Fatal };

    struct OD_API LogEntry{
        Level level;
        std::string message;
    };

    #if defined(__GNUC__) || defined(__clang__)
    __attribute__((format(printf, 2, 3)))
    #endif
    static void Write(Level level, const char* format, ...);
    static void DrainQueue();
    static const std::vector<LogEntry>& GetEntries();
    static void EntriesClear();

private:
    static void Init();
    static void Shutdown();
};

}

#if not defined(FINAL_BUILD) || defined(USE_LOG_ON_FINAL_BUILD)
    #define LogInfo(...) ::OD::Log::Write(::OD::Log::Level::Info, __VA_ARGS__)
    #define LogWarning(...) ::OD::Log::Write(::OD::Log::Level::Warning, __VA_ARGS__)
    #define LogError(...) ::OD::Log::Write(::OD::Log::Level::Error, __VA_ARGS__)
    #define LogFatal(...) ::OD::Log::Write(::OD::Log::Level::Fatal, __VA_ARGS__)

    #define LogInfoExtra(...) ::OD::Log::Write(::OD::Log::Level::Info, __VA_ARGS__)
    #define LogWarningExtra(...) ::OD::Log::Write(::OD::Log::Level::Warning, __VA_ARGS__)
    #define LogErrorExtra(...) ::OD::Log::Write(::OD::Log::Level::Error, __VA_ARGS__)
    #define LogFatalExtra(...) ::OD::Log::Write(::OD::Log::Level::Fatal, __VA_ARGS__)
#else
    #define LogInfo(...)
	#define LogWarning(...)
	#define LogError(...)
    #define LogFatal(...)

    #define LogInfoExtra(...)
	#define LogWarningExtra(...)
	#define LogErrorExtra(...)
    #define LogFatalExtra(...)
#endif