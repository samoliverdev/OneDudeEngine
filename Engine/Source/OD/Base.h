#pragma once
#include "Defines.h"
#include "OD/Core/Assert.h"
#include "OD/Core/Ref.h"
#include "OD/Core/Type.h"
#include <stdio.h>
#include <stdarg.h>
#include <queue> 
#include <vector>

#include "OD/Core/Log.h"
//#include <spdlog/spdlog.h>

//#include <new>
//#include <cstddef>

//OD_API void* __cdecl operator new[](size_t size, const char* pName, int flags, unsigned debugFlags, const char* file, int line);
//OD_API void* __cdecl operator new[](size_t size, size_t alignment, size_t alignmentOffset, const char* pName, int flags, unsigned debugFlags, const char* file, int line);

static const char* LogColors[] = {
    "\033[\033[0m",    //Reset Info
    "\033[0;33m",      //Yellow Warning
    "\033[0;31m",      //Red Error
    "\033[0;36m",      //Cyan Fatal
};

// logging macros
//#if defined(_DEBUG)
/*#ifdef NDEBUG
    #define LogWarning
	#define LogError
	#define LogInfo
    #define LogFatal

    #define LogInfoExtra
	#define LogWarningExtra
	#define LogErrorExtra
    #define LogFatalExtra
#else*/
#if defined(__EMSCRIPTEN__)

	#define _LOG(level, colorIndex, ...) \
        printf("%s [%s] ", LogColors[colorIndex], level); \
        printf(__VA_ARGS__); \
        printf("\n");

    #define _LOG_Extra(level, colorIndex, ...) \
        printf("%s [%s] ", LogColors[colorIndex], level); \
        printf(__VA_ARGS__); \
        printf(" | %s %d", __FILE__, __LINE__); \
        printf("\n");
#else

    #define _LOG(level, colorIndex, ...) \
        fprintf(stderr, "%s [%s] ", LogColors[colorIndex], level); \
        fprintf(stderr, __VA_ARGS__); \
        fprintf(stderr, "\n");

    #define _LOG_Extra(level, colorIndex, ...) \
        fprintf(stderr, "%s [%s] ", LogColors[colorIndex], level); \
        fprintf(stderr, __VA_ARGS__); \
        fprintf(stderr, " | %s %d", __FILE__, __LINE__); \
        fprintf(stderr, "\n");

#endif

/*
#ifndef FINAL_BUILD
    #define LogInfo(...) _LOG("info", 0, __VA_ARGS__)
	#define LogWarning(...) _LOG("warning", 1, __VA_ARGS__)
	#define LogError(...) _LOG("error", 2, __VA_ARGS__)
    #define LogFatal(...) _LOG("fatal", 3, __VA_ARGS__)

    #define LogInfoExtra(...) _LOG_Extra("info", 0, __VA_ARGS__)
	#define LogWarningExtra(...) _LOG_Extra("warning", 1, __VA_ARGS__)
	#define LogErrorExtra(...) _LOG_Extra("error", 2, __VA_ARGS__)
    #define LogFatalExtra(...) _LOG_Extra("fatal", 3, __VA_ARGS__)

    #define LogInfo(...)   ::OD::Log::GetLogger()->info(__VA_ARGS__)
    #define LogWarning(...)  ::OD::Log::GetLogger()->warn(__VA_ARGS__)
    #define LogError(...)  ::OD::Log::GetLogger()->error(__VA_ARGS__)
    #define LogFatal(...)  ::OD::Log::GetLogger()->critical(__VA_ARGS__)

    #define LogInfoExtra(...)   ::OD::Log::GetLogger()->info(__VA_ARGS__)
    #define LogWarningExtra(...)  ::OD::Log::GetLogger()->warn(__VA_ARGS__)
    #define LogErrorExtra(...)  ::OD::Log::GetLogger()->error(__VA_ARGS__)
    #define LogFatalExtra(...)  ::OD::Log::GetLogger()->critical(__VA_ARGS__)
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
*/
//#endif

namespace OD {

class IdPool{
public:
    IdPool() = default;

    int Pop(){
        if (!freeIds.empty()) {
            int id = freeIds.front();
            freeIds.pop();
            return id;
        }
        return nextId++;
    }

    void Push(int id){
        assert(id < nextId && "Trying to release invalid ID");
        freeIds.push(id);
    }

    int TotalIssued() const{
        return nextId;
    }

private:
    int nextId = 0;
    std::queue<int> freeIds;
};

template<typename T>
struct ReusableVector{
    std::vector<T> data;
    size_t count = 0;

    void clear(){ count = 0; }

    void push_back(const T& v){
        if (count >= data.size()) data.push_back(v);
        else data[count] = v;
        count++;
    }

    T& operator[](size_t i){ return data[i]; }
    const T& operator[](size_t i) const { return data[i]; }

    size_t size() const { return count; }

    typename std::vector<T>::iterator begin(){ return data.begin(); }
    typename std::vector<T>::iterator end(){ return data.begin() + count; }
};

using uuid64 = size_t;
uuid64 generate_uuid();

/*#define HAS_TEMPLATE_FUNC(func, name)                                        \
    template <typename T, typename = int> struct name : std::false_type {}; \
    template <typename T> struct name<T, decltype(&T::template func)> : std::true_type {};*/  //Not Working
   

}
