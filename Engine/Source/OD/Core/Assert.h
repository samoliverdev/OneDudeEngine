#pragma once

#include "OD/Core/Log.h"
#include <cassert>
#include <cstdlib>

#if defined(_MSC_VER)
    #include <intrin.h>
    #define DEBUG_BREAK() __debugbreak()
#elif defined(__GNUC__) || defined(__clang__)
    #include <signal.h>
    #define DEBUG_BREAK() raise(SIGTRAP)
#else
    #define DEBUG_BREAK() abort()
#endif

#define Assert(expr) \
    do { \
        if(!(expr)){ \
            LogFatal("Assertion failed: %s, file %s, line %d", #expr, __FILE__, __LINE__); \
            DEBUG_BREAK(); \
        } \
    } while (0)
