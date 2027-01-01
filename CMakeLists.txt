cmake_minimum_required(VERSION 3.16)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF) # disables MSVC/GNU extensions
#set(CMAKE_COMPILE_WARNING_AS_ERROR OFF)

option(OD_ENGINE_SHARED_LIBRARY "Engine Shared Library" ON)
option(OD_USE_ASSIMP "Use Assimp support" ON)
option(OD_BUILD_SANDBOX "BUILD_SANDBOX" ON)
option(OD_BUILD_EDITOR "BUILD_EDITOR" ON)
option(OD_BUILD_DYNAMIC_MODULE "BUILD_DYNAMIC_MODULE" ON)
option(OD_SUPPORT_OPENGL "SUPPORT_OPENGL" ON)
option(OD_SUPPORT_WEBGPU "SUPPORT_WEBGPU" OFF)

#set(OD_PHYSICS_BACKEND "BOX3D" CACHE STRING "Physics backend (JOLT or BOX3D)")
#set_property(CACHE OD_PHYSICS_BACKEND PROPERTY STRINGS JOLT BOX3D)
#string(TOUPPER "${OD_PHYSICS_BACKEND}" OD_PHYSICS_BACKEND)
#if(NOT OD_PHYSICS_BACKEND STREQUAL "JOLT" AND NOT OD_PHYSICS_BACKEND STREQUAL "BOX3D")
#    message(FATAL_ERROR "OD_PHYSICS_BACKEND must be JOLT or BOX3D")
#endif()

option(OD_USE_MSVC_RUNTIME_LIBRARY_DLL "Use MSVC Runtime Library Dll" ON)
option(OD_USE_SANITIZE_ADDRESS "Use Sanitize Address" OFF)

option(OD_ADD_RUNTIME_TO_BIN "ADD_RUNTIME_TO_BIN" ON)

#----------------s------------------

message(STATUS "#-------------USE_ASSIMP is: ${OD_USE_ASSIMP}")


#if(MSVC)
    cmake_policy(SET CMP0091 NEW)
    if(OD_USE_MSVC_RUNTIME_LIBRARY_DLL)
        set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")# CACHE STRING "" FORCE)
    else()
        set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")# CACHE STRING "" FORCE)
    endif()

    #add_compile_options(/O2)
    # SSE2 is the default on x64; clang-cl rejects an explicit /arch:SSE2.
    #add_compile_options(/Qvec-report:2)

    add_compile_options("$<$<COMPILE_LANG_AND_ID:CXX,MSVC>:/permissive-;/Zc:preprocessor;/Zc:__cplusplus>")

    #add_compile_options(/Bt+)# profiling
    #add_compile_options(/d2cgsummary) # profiling 2

#endif()

project(Engine)

if(MSVC AND NOT CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "GNU")
    set(OD_MSVC_STYLE_DRIVER ON)
else()
    set(OD_MSVC_STYLE_DRIVER OFF)
endif()

if(OD_USE_SANITIZE_ADDRESS)
    if(OD_MSVC_STYLE_DRIVER)
        add_compile_options(/fsanitize=address /Zi)
        add_link_options(/fsanitize=address)
    else()
        add_compile_options(-fsanitize=address -g)
        add_link_options(-fsanitize=address)
    endif()
endif()

# Keep assertions enabled in Release without changing optimization or other configurations.
foreach(language IN ITEMS C CXX)
    set(release_flags "CMAKE_${language}_FLAGS_RELEASE")
    string(REGEX REPLACE "(^|[ \t])[-/]D[ \t]*NDEBUG(=[^ \t]+)?([ \t]|$)" " "
        ${release_flags} "${${release_flags}}")
    string(STRIP "${${release_flags}}" ${release_flags})
endforeach()

#option(EMSCRIPTEN "EMSCRIPTEN" OFF)

#----------------Engine------------------


if(EMSCRIPTEN)
    message("Using emscripten!")
    #option(ENGINE_SHARED_LIBRARY "" OFF)
    set(OD_ENGINE_SHARED_LIBRARY OFF CACHE BOOL "" FORCE)
    set(OD_BUILD_EDITOR OFF CACHE BOOL "" FORCE)
    set(OD_BUILD_DYNAMIC_MODULE OFF CACHE BOOL "" FORCE)
    set(OD_SUPPORT_WEBGPU OFF CACHE BOOL "" FORCE)
    add_compile_options($<$<COMPILE_LANGUAGE:CXX>:-Wno-nontrivial-memaccess>)
elseif(WIN32)
    if(OD_MSVC_STYLE_DRIVER)
        add_compile_options(/WX- /bigobj)
        add_compile_options($<$<COMPILE_LANG_AND_ID:C,MSVC>:/MP> $<$<COMPILE_LANG_AND_ID:CXX,MSVC>:/MP>)
    endif()
elseif(UNIX)
    set(CMAKE_POSITION_INDEPENDENT_CODE ON)
endif()

set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)

set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(ASSIMP_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(ASSIMP_INSTALL OFF CACHE BOOL "" FORCE)
set(ASSIMP_BUILD_ALL_EXPORTERS_BY_DEFAULT  OFF CACHE BOOL "" FORCE)
set(ASSIMP_NO_EXPORT  ON CACHE BOOL "" FORCE)
set(ASSIMP_BUILD_DRACO_STATIC  ON CACHE BOOL "" FORCE)
if(OD_USE_MSVC_RUNTIME_LIBRARY_DLL)
    set(USE_STATIC_CRT Off CACHE BOOL "" FORCE)
else()
    set(USE_STATIC_CRT ON CACHE BOOL "" FORCE)
endif()

set(YAML_BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(YAML_CPP_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
set(YAML_CPP_INSTALL OFF CACHE BOOL "" FORCE)

set(FT_WITH_BZIP2 OFF CACHE BOOL "" FORCE)
set(FT_WITH_HARFBUZZ OFF CACHE BOOL "" FORCE)
set(FT_WITH_PNG OFF CACHE BOOL "" FORCE)
set(FT_WITH_ZLIB OFF CACHE BOOL "" FORCE)

set(RECASTNAVIGATION_DEMO OFF CACHE BOOL "" FORCE)
set(RECASTNAVIGATION_TESTS OFF CACHE BOOL "" FORCE)
set(RECASTNAVIGATION_EXAMPLES OFF CACHE BOOL "" FORCE)

#set(TF_BUILD_TESTS OFF CACHE BOOL "" FORCE)
#set(TF_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)

set(SOL2_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)

set(ENABLE_OPT OFF CACHE BOOL "" FORCE)

set(SPIRV_REFLECT_EXECUTABLE OFF CACHE BOOL "" FORCE)
set(SPIRV_REFLECT_STATIC_LIB ON CACHE BOOL "" FORCE)

set(ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
if(OD_USE_MSVC_RUNTIME_LIBRARY_DLL)
    set(USE_STATIC_MSVC_RUNTIME_LIBRARY OFF CACHE BOOL "" FORCE)
else()
    set(USE_STATIC_MSVC_RUNTIME_LIBRARY ON CACHE BOOL "" FORCE)
endif()

#add_subdirectory(Engine/ThirdParty/glm-1.0.1) 

if(EMSCRIPTEN)
    message("Using emscripten!2")
    message(${OD_ENGINE_SHARED_LIBRARY})
else()  
    add_subdirectory(Engine/ThirdParty/glfw)
endif()

add_subdirectory(Engine/ThirdParty/lua-5.1.5)
add_subdirectory(Engine/ThirdParty/sol2) 

if(OD_USE_ASSIMP)
    set(ASSIMP_WARNINGS_AS_ERRORS OFF CACHE BOOL "Treat Assimp warnings as errors" FORCE)
    add_subdirectory(Engine/ThirdParty/assimp)
    target_compile_options(assimp PRIVATE "$<$<COMPILE_LANG_AND_ID:CXX,Clang>:-Wno-deprecated-copy>")
endif()

#add_subdirectory(Engine/ThirdParty/soloud)
add_subdirectory(Engine/ThirdParty/freetype)
add_subdirectory(Engine/ThirdParty/recastnavigation)
add_subdirectory(Engine/ThirdParty/efsw)

#if(OD_PHYSICS_BACKEND STREQUAL "JOLT")
    add_compile_definitions(JPH_DEBUG_RENDERER)
    # Jolt exports its CPU flags to consumers. Keep the engine's x86 baseline at SSE2.
    foreach(jolt_feature USE_SSE4_1 USE_SSE4_2 USE_AVX USE_AVX2 USE_AVX512 USE_LZCNT USE_TZCNT USE_F16C USE_FMADD)
        set(${jolt_feature} OFF CACHE BOOL "Keep Jolt compatible with SSE2 CPUs" FORCE)
    endforeach()
    add_subdirectory(Engine/ThirdParty/JoltPhysics-5.3.0/Build)
    # Jolt adds NDEBUG to itself and its consumers. Keep standard Release assertions enabled.
    foreach(jolt_property IN ITEMS COMPILE_DEFINITIONS INTERFACE_COMPILE_DEFINITIONS)
        get_property(jolt_definitions TARGET Jolt PROPERTY ${jolt_property})
        list(TRANSFORM jolt_definitions
            REPLACE "^\\$<\\$<CONFIG:Release,([^>]+)>:NDEBUG>$" "$<$<CONFIG:\\1>:NDEBUG>")
        set_property(TARGET Jolt PROPERTY ${jolt_property} "${jolt_definitions}")
    endforeach()
#else()
    # Box3D is embedded as a library; do not build its standalone targets.
    set(BOX3D_SAMPLES OFF CACHE BOOL "" FORCE)
    set(BOX3D_UNIT_TESTS OFF CACHE BOOL "" FORCE)
    set(BOX3D_BENCHMARKS OFF CACHE BOOL "" FORCE)
    set(BOX3D_DOCS OFF CACHE BOOL "" FORCE)
    add_subdirectory(Engine/ThirdParty/box3d)
    target_compile_definitions(box3d PRIVATE "$<$<COMPILE_LANG_AND_ID:C,Clang>:BOX3D_DISABLE_AVX2>")
#endif()

set(MSDF_ATLAS_BUILD_STANDALONE OFF CACHE BOOL "" FORCE)
set(MSDF_ATLAS_USE_VCPKG OFF CACHE BOOL "" FORCE)
set(MSDF_ATLAS_MSDFGEN_EXTERNAL OFF CACHE BOOL "" FORCE)
set(MSDF_ATLAS_USE_SKIA OFF CACHE BOOL "" FORCE)
if(OD_USE_MSVC_RUNTIME_LIBRARY_DLL)
    set(MSDF_ATLAS_DYNAMIC_RUNTIME ON CACHE BOOL "" FORCE)
else()
    set(MSDF_ATLAS_DYNAMIC_RUNTIME OFF CACHE BOOL "" FORCE)
endif()
add_subdirectory(Engine/ThirdParty/msdf-atlas-gen)
if(OD_MSVC_STYLE_DRIVER)
    target_compile_definitions(msdf-atlas-gen PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()

#if(OD_SUPPORT_WEBGPU)
    add_subdirectory(Engine/ThirdParty/glslang)
    add_subdirectory(Engine/ThirdParty/SPIRV-Reflect)
#endif()
#add_subdirectory(Engine/ThirdParty/imgui)
#add_subdirectory(Engine/ThirdParty/SPIRV-Cross)
#add_subdirectory(Engine/ThirdParty/EASTL)
#add_subdirectory(engine/ThirdParty/taskflow)

#add_subdirectory(Engine/ThirdParty/tinygltf)

if(OD_SUPPORT_WEBGPU) 
    #FetchContent_Declare(
    #webgpu
    #GIT_REPOSITORY https://github.com/eliemichel/WebGPU-distribution
    #GIT_TAG        main #<branch_name>
    #)
    #FetchContent_MakeAvailable(webgpu)
    add_subdirectory(Engine/ThirdParty/webgpu)
    add_subdirectory(Engine/ThirdParty/glfw3webgpu)
endif()

add_subdirectory(Engine/ThirdParty/unordered_dense-4.8.1)
add_subdirectory(Engine/ThirdParty/tomlplusplus-3.4.0)
add_subdirectory(Engine/ThirdParty/bitsery)

add_subdirectory(Engine/ThirdParty/spdlog-1.17.0)

set(MINIZ_STANDALONE_PROJECT OFF CACHE BOOL "" FORCE)
add_subdirectory(Engine/ThirdParty/miniz)

set(PHYSFS_BUILD_SHARED FALSE CACHE BOOL "" FORCE)
set(PHYSFS_BUILD_TEST FALSE CACHE BOOL "" FORCE)
set(PHYSFS_BUILD_DOCS FALSE CACHE BOOL "" FORCE)
add_subdirectory(Engine/ThirdParty/physfs-release-3.2.0)
if(CMAKE_C_COMPILER_ID STREQUAL "Clang" AND CMAKE_C_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
    get_target_property(physfs_compile_options physfs-static COMPILE_OPTIONS)
    list(REMOVE_ITEM physfs_compile_options -Wall)
    set_property(TARGET physfs-static PROPERTY COMPILE_OPTIONS ${physfs_compile_options} -clang:-Wall)
endif()

#set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

#set(CMAKE_CXX_STANDARD 17)
set(DEFAULT_PROJECT_PATH "${CMAKE_CURRENT_SOURCE_DIR}/Sandbox/" CACHE STRING "")
MESSAGE("DEFAULT_PROJECT_PATH? " ${DEFAULT_PROJECT_PATH})

#MESSAGE("#---------USE_MSVC_RUNTIME_LIBRARY_DLL? " ${USE_MSVC_RUNTIME_LIBRARY_DLL})

message(STATUS "OD_USE_MSVC_RUNTIME_LIBRARY_DLL = ${OD_USE_MSVC_RUNTIME_LIBRARY_DLL}")
message(STATUS "USE_STATIC_MSVC_RUNTIME_LIBRARY = ${USE_STATIC_MSVC_RUNTIME_LIBRARY}")
message(STATUS "MSDF_ATLAS_DYNAMIC_RUNTIME = ${MSDF_ATLAS_DYNAMIC_RUNTIME}")
message(STATUS "USE_STATIC_CRT = ${USE_STATIC_CRT}")

if(OD_ADD_RUNTIME_TO_BIN)
    set(CMAKE_DEBUG_POSTFIX "")
    set(CMAKE_RELEASE_POSTFIX "")
    set(CMAKE_RELWITHDEBINFO_POSTFIX "")
    set(CMAKE_MINSIZEREL_POSTFIX "")
    set(RUN_TREE ${CMAKE_CURRENT_SOURCE_DIR}/Bin)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${RUN_TREE})
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_DEBUG ${RUN_TREE})
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_RELEASE ${RUN_TREE})
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_RELWITHDEBINFO ${RUN_TREE})
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_MINSIZEREL ${RUN_TREE})
    set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${RUN_TREE})
    set(CMAKE_LIBRARY_OUTPUT_DIRECTORY_DEBUG ${RUN_TREE})
    set(CMAKE_LIBRARY_OUTPUT_DIRECTORY_RELEASE ${RUN_TREE})
    set(CMAKE_LIBRARY_OUTPUT_DIRECTORY_RELWITHDEBINFO ${RUN_TREE})
    set(CMAKE_LIBRARY_OUTPUT_DIRECTORY_MINSIZEREL ${RUN_TREE})
    set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${RUN_TREE})
    set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY_DEBUG ${RUN_TREE})
    set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY_RELEASE ${RUN_TREE})
    set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY_RELWITHDEBINFO ${RUN_TREE})
    set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY_MINSIZEREL ${RUN_TREE})
endif()

if(WIN32 OR (CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT ANDROID))
    add_executable(onedude Tools/onedude.cpp)
    target_include_directories(onedude PRIVATE Engine/Source)
    if(MINGW)
        target_link_options(onedude PRIVATE -municode)
    endif()
endif()

file(GLOB_RECURSE ENGINE_SOURCE_FILES CONFIGURE_DEPENDS
    Engine/ThirdParty/tinyfiledialogs/*.c
    #Engine/ThirdParty/glad/*.c 
    Engine/ThirdParty/stb/*.c 
    Engine/ThirdParty/cgltf/*.c
    #engine/ThirdParty/glm/*.cpp
    #Engine/ThirdParty/imgui/*.cpp 
    Engine/ThirdParty/ImGuizmo/*.cpp 
    Engine/ThirdParty/entt-3.13.2/src/*.cpp
    Engine/ThirdParty/miniaudio/*.c
    Engine/Source/*.cpp
)
set(ENGINE_SOURCE_FILES ${ENGINE_SOURCE_FILES} Engine/ThirdParty/tinygltf/tiny_gltf.cc)
set_source_files_properties(
    Engine/Source/OD/Physics/Box3DPhysicsSystem.cpp
    Engine/Source/OD/Physics/JoltPhysicsSystem.cpp
    PROPERTIES OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/Engine/Source/OD/Physics/PhysicsSystem.h"
)

set(ENGINE_SOURCE_FILES ${ENGINE_SOURCE_FILES} Engine/ThirdParty/tinyobjloader/tiny_obj_loader.cc)
set(ENGINE_SOURCE_FILES ${ENGINE_SOURCE_FILES}
    Engine/ThirdParty/imgui/imgui.cpp
    Engine/ThirdParty/imgui/imgui_draw.cpp
    Engine/ThirdParty/imgui/imgui_demo.cpp
    Engine/ThirdParty/imgui/imgui_tables.cpp
    Engine/ThirdParty/imgui/imgui_widgets.cpp
    Engine/ThirdParty/imgui/backends/imgui_impl_glfw.cpp
    Engine/ThirdParty/imgui/backends/imgui_impl_vulkan.cpp
)

set(ENGINE_SOURCE_FILES ${ENGINE_SOURCE_FILES} Engine/ThirdParty/vk-bootstrap/VkBootstrap.cpp)
set(ENGINE_SOURCE_FILES ${ENGINE_SOURCE_FILES} Engine/ThirdParty/vk_mem_alloc.cpp)
if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    set_property(SOURCE Engine/ThirdParty/vk_mem_alloc.cpp APPEND PROPERTY
        COMPILE_OPTIONS -Wno-nullability-completeness)
endif()

if(OD_SUPPORT_OPENGL)
    list(APPEND ENGINE_SOURCE_FILES Engine/ThirdParty/imgui/backends/imgui_impl_opengl3.cpp)
    if(WIN32)
        # The engine PCH already contains CRT declarations with deprecation attributes.
        set_source_files_properties(Engine/ThirdParty/imgui/backends/imgui_impl_opengl3.cpp
            PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
        set_property(SOURCE Engine/ThirdParty/imgui/backends/imgui_impl_opengl3.cpp APPEND PROPERTY
            COMPILE_DEFINITIONS _CRT_SECURE_NO_WARNINGS)
    endif()
endif()
if(OD_SUPPORT_WEBGPU)
set(ENGINE_SOURCE_FILES ${ENGINE_SOURCE_FILES}
    Engine/ThirdParty/imgui/backends/imgui_impl_wgpu.cpp
)
endif()

if(OD_ENGINE_SHARED_LIBRARY)
    add_library(Engine SHARED ${ENGINE_SOURCE_FILES})
    target_compile_definitions(Engine PRIVATE OD_BUILD_DLL)
else()
    add_library(Engine STATIC ${ENGINE_SOURCE_FILES})
    target_compile_definitions(Engine PUBLIC OD_STATIC)
endif()
#set_target_properties(Engine PROPERTIES UNITY_BUILD ON)#Thi is to compile fast, but has some erro on compile engine
#set_target_properties(Engine PROPERTIES
#    CXX_STANDARD 17
#    CXX_STANDARD_REQUIRED ON
#    CXX_EXTENSIONS OFF
#    COMPILE_WARNING_AS_ERROR ON
#)
target_precompile_headers(Engine 
    PRIVATE $<$<COMPILE_LANGUAGE:CXX>:${CMAKE_CURRENT_SOURCE_DIR}/Engine/Source/OD/pch.h>
    #PRIVATE $<$<COMPILE_LANGUAGE:CXX>:${CMAKE_CURRENT_SOURCE_DIR}/Engine/Source/OD/GlmPch.h>
) #INTERFACE
# The vendored MSVC path mixes SSE4.1 and SSE2 in one file. Clang rejects
# those intrinsics at the SSE2 baseline; the engine has a software fallback.
if(NOT EMSCRIPTEN AND NOT ANDROID AND CMAKE_SIZEOF_VOID_P EQUAL 8
   AND NOT (WIN32 AND CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
   AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(AMD64|amd64|x86_64|X86_64)$"
   AND NOT CMAKE_GENERATOR_PLATFORM MATCHES "^[Aa][Rr][Mm]"
   AND NOT CMAKE_OSX_ARCHITECTURES MATCHES "arm64"
)
    set(MOC_DIR Engine/ThirdParty/MaskedOcclusionCulling)
    add_library(od_masked_occlusion_culling STATIC
        ${MOC_DIR}/MaskedOcclusionCulling.cpp
        ${MOC_DIR}/MaskedOcclusionCullingAVX2.cpp
        ${MOC_DIR}/MaskedOcclusionCullingAVX512.cpp
    )
    set_target_properties(od_masked_occlusion_culling PROPERTIES POSITION_INDEPENDENT_CODE ON)
    if(MSVC)
        set_source_files_properties(${MOC_DIR}/MaskedOcclusionCullingAVX2.cpp PROPERTIES COMPILE_OPTIONS "/arch:AVX2")
    else()
        set_source_files_properties(${MOC_DIR}/MaskedOcclusionCulling.cpp PROPERTIES COMPILE_OPTIONS "-msse4.1")
        set_source_files_properties(${MOC_DIR}/MaskedOcclusionCullingAVX2.cpp PROPERTIES COMPILE_OPTIONS "-mavx2;-mfma")
    endif()
    target_link_libraries(Engine PRIVATE od_masked_occlusion_culling)
    target_compile_definitions(Engine PRIVATE OD_HAS_MOC=1)
endif()

target_compile_definitions(Engine PUBLIC OPENGL_SUPPORT)
if(OD_SUPPORT_WEBGPU)
    target_compile_definitions(Engine PUBLIC WEBGPU_SUPPORT)
endif()

target_include_directories(Engine PUBLIC 
    Engine/ThirdParty/
    Engine/ThirdParty/glm-1.0.1/
    Engine/ThirdParty/glad46core/
    Engine/ThirdParty/tinygltf/
    Engine/ThirdParty/tinyobjloader/
    Engine/ThirdParty/lua-5.1.5/src/
    Engine/ThirdParty/sol2/include/
    Engine/ThirdParty/cgltf/
    Engine/ThirdParty/cereal/include/
    Engine/ThirdParty/magic_enum/include/
    Engine/ThirdParty/imgui/
    Engine/ThirdParty/ImGuizmo/
    Engine/ThirdParty/glfw/include/
    Engine/ThirdParty/assimp/include/
    Engine/ThirdParty/JoltPhysics-5.3.0/
    Engine/ThirdParty/entt-3.13.2/src/
    Engine/ThirdParty/soloud/include/
    Engine/ThirdParty/freetype/include/
    Engine/ThirdParty/recastnavigation/Recast/Include/
    Engine/ThirdParty/recastnavigation/Detour/Include/
    Engine/ThirdParty/recastnavigation/DetourCrowd/Include/
    Engine/ThirdParty/recastnavigation/Detour/Include/
    Engine/ThirdParty/taskflow/
    Engine/ThirdParty/SPIRV-Reflect/
    Engine/ThirdParty/efsw/include/
    Engine/ThirdParty/msdf-atlas-gen/msdf-atlas-gen/
    Engine/ThirdParty/unordered_dense-4.8.1/include/
    Engine/ThirdParty/tomlplusplus-3.4.0/include/
    Engine/ThirdParty/bitsery/include/
    Engine/ThirdParty/miniz/
    Engine/ThirdParty/physfs-release-3.2.0/src/
    Engine/ThirdParty/miniaudio/
    Engine/ThirdParty/box3d/include/

    C:/VulkanSDK/1.4.357.0/Include/

    #Engine/ThirdParty/tinygltf/
    #Engine/ThirdParty/SPIRV-Cross/
    #Engine/ThirdParty/EASTL/include/
    Engine/Source/
)
#target_include_directories(Engine PUBLIC 
#    Engine/ThirdParty/glm-1.0.1/
#    Engine/ThirdParty/cereal/include/
#    Engine/Source/
#)

target_link_libraries(Engine PUBLIC 
    LUA
    sol2
    glfw 
    #assimp
    #soloud
    freetype
    DebugUtils Detour DetourCrowd DetourTileCache Recast
    efsw
    msdf-atlas-gen
    unordered_dense
    tomlplusplus_tomlplusplus
    Bitsery::bitsery
    miniz
    physfs-static
    #glslang glslang-default-resource-limits
    #spirv-reflect-static
    #spirv-cross-core spirv-cross-c 
    #EASTL
)

#if(OD_PHYSICS_BACKEND STREQUAL "JOLT")
    target_link_libraries(Engine PUBLIC Jolt)
    #target_compile_definitions(Engine PUBLIC OD_PHYSICS_BACKEND_JOLT OD_PHYSICS_BACKEND_JOLT)
#else()
    target_link_libraries(Engine PUBLIC box3d::box3d)
    #target_compile_definitions(Engine PUBLIC OD_PHYSICS_BACKEND_BOX3D UseBox3DPhysics)
#endif()

set(Vulkan_ROOT "C:/VulkanSDK/1.4.357.0")
find_package(Vulkan REQUIRED)
target_link_libraries(Engine PRIVATE Vulkan::Vulkan)

target_link_libraries(Engine PRIVATE spdlog::spdlog $<$<BOOL:${MINGW}>:ws2_32>)
if(WIN32)
    target_link_libraries(Engine PRIVATE comctl32)
endif()
#if(OD_SUPPORT_WEBGPU)
    target_link_libraries(Engine PRIVATE glslang glslang-default-resource-limits spirv-reflect-static)
#endif()
if(OD_USE_ASSIMP)
    target_link_libraries(Engine PRIVATE assimp)
    target_compile_definitions(Engine PRIVATE USE_ASSIMP)
endif()
#target_link_libraries(Engine PRIVATE tinygltf) 
if(OD_SUPPORT_WEBGPU)
    target_link_libraries(Engine PRIVATE webgpu glfw3webgpu)
    target_copy_webgpu_binaries(Engine)
endif()
if(EMSCRIPTEN)
    target_compile_definitions(Engine PRIVATE -DEMSCRIPTEN=1)
    set_target_properties(Engine PROPERTIES LINK_FLAGS "-s USE_GLFW=3 -s USE_WEBGL2=1 -s FULL_ES3=1")
endif()
#set_target_properties(Engine PROPERTIES MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
#if(Clang)
#    target_compile_options(Engine PRIVATE -fsanitize=address)
#    target_link_options(Engine PRIVATE -fsanitize=address)
#endif()
#set_property(TARGET Engine PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")

#----------------Editor------------------
if(OD_BUILD_EDITOR)
    project(Editor)

    file(GLOB_RECURSE EDITOR_SOURCE_FILES Editor/Source/*.cpp)
    add_executable(Editor ${EDITOR_SOURCE_FILES})
    target_precompile_headers(Editor PRIVATE $<$<COMPILE_LANGUAGE:CXX>:${CMAKE_CURRENT_SOURCE_DIR}/Engine/Source/OD/pch.h>)
    target_include_directories(Editor PRIVATE Engine/Source/)
    target_include_directories(Editor PRIVATE Editor/Source/)
    target_link_libraries(Editor Engine)
    target_compile_definitions(Editor PRIVATE RESOURCES_PATH="${CMAKE_CURRENT_SOURCE_DIR}/Editor/")
    target_compile_definitions(Editor PRIVATE ENGINE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/")
    add_custom_command(
        TARGET Editor POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different ${CMAKE_CURRENT_SOURCE_DIR}/Engine/Content/ ${CMAKE_CURRENT_SOURCE_DIR}/Editor/Content
    )
    add_custom_command(
        TARGET Editor POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different ${CMAKE_CURRENT_SOURCE_DIR}/Engine/Content ${CMAKE_CURRENT_SOURCE_DIR}/Editor/Content/ProjectTemplate/Content
    )
    #set_target_properties(Editor PROPERTIES MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
endif()

#----------------Sandbox------------------
if(OD_BUILD_SANDBOX)
    project(Sandbox)
    file(GLOB_RECURSE SANDBOX_SOURCE_FILES CONFIGURE_DEPENDS Sandbox/Source/*.cpp)
    add_executable(Sandbox ${SANDBOX_SOURCE_FILES})
    target_precompile_headers(Sandbox PRIVATE $<$<COMPILE_LANGUAGE:CXX>:${CMAKE_CURRENT_SOURCE_DIR}/Engine/Source/OD/pch.h>)
    target_include_directories(Sandbox PRIVATE Engine/Source/)
    target_include_directories(Sandbox PRIVATE Sandbox/Source/)
    target_link_libraries(Sandbox Engine)
    target_compile_definitions(Sandbox PRIVATE RESOURCES_PATH="${DEFAULT_PROJECT_PATH}")
    #add_custom_command(
    #    TARGET Sandbox POST_BUILD
    #    COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different ${CMAKE_CURRENT_SOURCE_DIR}/Engine/Content/ ${CMAKE_CURRENT_SOURCE_DIR}/Sandbox/Content
    #)

    add_custom_target(CopyEngineContent ALL
        COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different ${CMAKE_CURRENT_SOURCE_DIR}/Engine/Content/ ${CMAKE_CURRENT_SOURCE_DIR}/Sandbox/Content
        COMMENT "Copying Engine Content"
    )
    add_dependencies(Sandbox CopyEngineContent)

    if(EMSCRIPTEN)
        set_target_properties(Sandbox PROPERTIES SUFFIX ".html")
        target_compile_definitions(Sandbox PRIVATE -DEMSCRIPTEN=1)
        set_target_properties(Sandbox PROPERTIES LINK_FLAGS "-s USE_GLFW=3 -s USE_WEBGL2=1 -s FULL_ES3=1 -s ASYNCIFY -s -s EXPORTED_FUNCTIONS=_malloc,_free,setValue,_main -s EXPORTED_RUNTIME_METHODS=cwrap,ccall -s TOTAL_STACK=64MB -s INITIAL_MEMORY=128MB -s ALLOW_MEMORY_GROWTH -s ASSERTIONS -s NO_DISABLE_EXCEPTION_CATCHING --preload-file ${DEFAULT_PROJECT_PATH}Content@./")
        #set_target_properties(Sandbox PROPERTIES LINK_DEPENDS ${DEFAULT_PROJECT_PATH}Content/Engine/Shaders/Font.glsl)
        set_target_properties(Sandbox PROPERTIES LINK_DEPENDS ${DEFAULT_PROJECT_PATH}Content/Engine/Fonts/fa-solid-900.ttf)
        #set_target_properties(Sandbox PROPERTIES LINK_FLAGS "--preload-file ${DEFAULT_PROJECT_PATH}Content/Engine/Shaders/Font.glsl@./Font.glsl")
        #set_target_properties(Sandbox PROPERTIES LINK_FLAGS "--preload-file ${DEFAULT_PROJECT_PATH}Content/Engine/Fonts/fa-solid-900.ttf@./fa-solid-900.ttf")
    endif()
    #set_target_properties(Sandbox PROPERTIES MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
endif()

#----------------Dynamic module------------------
if(OD_BUILD_DYNAMIC_MODULE)
    project(DynamicModule)
    file(GLOB_RECURSE DYNAMIC_MODULE_SOURCE_FILES DynamicModule/Source/*.cpp)
    add_library(DynamicModule SHARED ${DYNAMIC_MODULE_SOURCE_FILES})
    target_precompile_headers(DynamicModule PRIVATE $<$<COMPILE_LANGUAGE:CXX>:${CMAKE_CURRENT_SOURCE_DIR}/Engine/Source/OD/pch.h>)
    #target_include_directories(dynamic_module PUBLIC engine/vendor/)
    #target_include_directories(dynamic_module PUBLIC engine/vendor/cereal/include/)
    #target_include_directories(dynamic_module PUBLIC engine/vendor/magic_enum/include/)
    #target_include_directories(DynamicModule PUBLIC Engine/vendor/taskflow/)
    target_include_directories(DynamicModule PRIVATE Engine/Source/)
    #target_include_directories(dynamic_module PUBLIC game/src/)
    target_link_libraries(DynamicModule Engine)
    #target_compile_definitions(DynamicModule PUBLIC RESOURCES_PATH="${CMAKE_CURRENT_SOURCE_DIR}")
    #set_target_properties(DynamicModule PROPERTIES MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
endif()

# Enable Disable Tests
if(On) 
    enable_testing()
    add_executable(TerrainSystemCpuTests Tests/TerrainSystemCpuTests.cpp)
    target_include_directories(TerrainSystemCpuTests PRIVATE Engine/Source)
    add_test(NAME TerrainSystemCpuTests COMMAND TerrainSystemCpuTests)
    project(Tests)

    add_subdirectory(Tests/googletest EXCLUDE_FROM_ALL)
    add_library(GTest::GTest INTERFACE IMPORTED)
    target_link_libraries(GTest::GTest INTERFACE gtest_main)

    file(GLOB_RECURSE TESTS_SOURCE_FILES Tests/Source/*.cpp)
    add_executable(Tests ${TESTS_SOURCE_FILES})

    target_precompile_headers(Tests PRIVATE $<$<COMPILE_LANGUAGE:CXX>:${CMAKE_CURRENT_SOURCE_DIR}/Engine/Source/OD/pch.h>)
    target_include_directories(Tests PRIVATE Engine/Source/)
    target_link_libraries(Tests Engine)
    target_compile_definitions(Tests PRIVATE RESOURCES_PATH="${DEFAULT_PROJECT_PATH}")
    target_compile_definitions(Tests PRIVATE TEST_SHADER_PATH="${CMAKE_CURRENT_SOURCE_DIR}/Tests/Shaders")
    target_compile_definitions(Tests PRIVATE $<$<BOOL:${OD_USE_ASSIMP}>:TEST_ASSIMP_IMPORT>)
    target_compile_definitions(Tests PRIVATE TERRAIN_TEST_PROJECT_PATH="${CMAKE_CURRENT_BINARY_DIR}/terrain-system-runtime/")

    #target_include_directories(Tests PUBLIC Engine/Source/)
    target_link_libraries(Tests GTest::GTest Engine)

    #add_test(tests_gtests Tests)
    include(GoogleTest)
    gtest_discover_tests(Tests)

    add_custom_target(CopyEngineContentToTest ALL
        COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different ${CMAKE_CURRENT_SOURCE_DIR}/Engine/Content/ ${CMAKE_CURRENT_SOURCE_DIR}/Tests/Content
        COMMENT "Copying Engine Content"
    )
    add_dependencies(Tests CopyEngineContentToTest)
    # Graphics acceptance tests must not overwrite the Sandbox project's settings.
    add_custom_target(CopyTerrainTestRuntimeContent
        COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different ${CMAKE_CURRENT_SOURCE_DIR}/Engine/Content/ ${CMAKE_CURRENT_BINARY_DIR}/terrain-system-runtime/Content
    )
    add_dependencies(Tests CopyTerrainTestRuntimeContent)

    add_executable(BatchRendererTests EXCLUDE_FROM_ALL Tests/Source/Test1.cpp Tests/BatchRendererGroupTest.cpp)
    target_include_directories(BatchRendererTests PRIVATE Engine/Source/)
    target_link_libraries(BatchRendererTests PRIVATE GTest::GTest Engine)
    target_compile_definitions(BatchRendererTests PRIVATE
        RESOURCES_PATH="${CMAKE_CURRENT_BINARY_DIR}/terrain-system-runtime/"
        TERRAIN_TEST_PROJECT_PATH="${CMAKE_CURRENT_BINARY_DIR}/terrain-system-runtime/")
    add_dependencies(BatchRendererTests CopyTerrainTestRuntimeContent)
endif()
