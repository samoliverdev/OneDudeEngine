#pragma once

#include "OD/Defines.h"
#include <cstdint>
#include <type_traits>
#include <typeindex>
#include <typeinfo>

namespace OD {

inline const uint32_t GetUniquiTypeid(){
    static uint32_t type = 1u;
    return type++;
}

template<typename T>
inline const uint32_t Typeid(){
    static const uint32_t type = GetUniquiTypeid();
    return type;
}

using TypeV = uint64_t;

class OD_API TypeRegistry{
public:
    static TypeV Generate();
    static TypeV Register(const char* name);
};

constexpr uint64_t _Hash_(const char* str){
    uint64_t hash = 1469598103934665603ULL;
    while(*str){
        hash ^= (uint64_t)(*str++);
        hash *= 1099511628211ULL;
    }
    return hash;
}

using Type = TypeV;

template<typename T>
Type GetType(){
    static Type id = _Hash_(typeid(T).name());
    return id;
}

}

#define HAS_MEM_FUNC(func, name) \
    template <typename T, typename = int> struct name : std::false_type {}; \
    template <typename T> struct name<T, decltype(&T::func, 0)> : std::true_type {};
