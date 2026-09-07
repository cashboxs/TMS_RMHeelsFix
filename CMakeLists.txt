cmake_minimum_required(VERSION 3.21)

project(TMS_RMHeelFix VERSION 1.1.0 LANGUAGES CXX)

if(NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "RaceMenu ABI compatibility requires MSVC x64.")
endif()
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreadedDLL")
set(CMAKE_MAP_IMPORTED_CONFIG_DEBUG Release)
set(CMAKE_MAP_IMPORTED_CONFIG_RELWITHDEBINFO Release)
set(CMAKE_MAP_IMPORTED_CONFIG_MINSIZEREL Release)

find_package(CommonLibSSE CONFIG REQUIRED)

set(headers
    src/PCH.h
    src/Config.h
    src/RacePresets.h
    src/Logger.h
    src/SKEEInterface.h
    src/HeelFixManager.h
    src/IntegratedKneeFix.h
)

set(sources
    src/Config.cpp
    src/RacePresets.cpp
    src/Logger.cpp
    src/SKEEInterface.cpp
    src/HeelFixManager.cpp
    src/IntegratedKneeFix.cpp
    src/plugin.cpp
)

set(plugin_metadata [=[
#include "PCH.h"

SKSEPluginInfo(
    .Version = REL::Version{ @PROJECT_VERSION_MAJOR@, @PROJECT_VERSION_MINOR@, @PROJECT_VERSION_PATCH@, 0 },
    .Name = "TMS_RMHeelFix"sv,
    .Author = "cashboxs"sv,
    .SupportEmail = ""sv,
    .StructCompatibility = SKSE::StructCompatibility::Independent,
    .RuntimeCompatibility = { REL::Version{ 1, 5, 97, 0 }, REL::Version{ 1, 6, 1170, 0 } },
    .MinimumSKSEVersion = REL::Version{ 0, 0, 0, 0 }
)
]=])
string(CONFIGURE "${plugin_metadata}" plugin_metadata @ONLY)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/PluginMetadata.cpp" "${plugin_metadata}")
add_library(${PROJECT_NAME} SHARED ${headers} ${sources} "${CMAKE_CURRENT_BINARY_DIR}/PluginMetadata.cpp")
target_link_libraries(${PROJECT_NAME} PRIVATE CommonLibSSE::CommonLibSSE)
target_compile_definitions(${PROJECT_NAME} PRIVATE __CMAKE_COMMONLIBSSE_PLUGIN=1)

target_compile_features(${PROJECT_NAME} PRIVATE cxx_std_23)
target_precompile_headers(${PROJECT_NAME} PRIVATE src/PCH.h)
set(SKSEMF_INCLUDE_DIR "" CACHE PATH "Directory containing SKSEMenuFramework.h")

find_path(SKSEMF_HEADER_DIR
    NAMES SKSEMenuFramework.h
    HINTS
        "${SKSEMF_INCLUDE_DIR}"
        "$ENV{SKSEMF_INCLUDE_DIR}"
        "${CMAKE_CURRENT_SOURCE_DIR}/external"
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
)

if(NOT SKSEMF_HEADER_DIR)
    message(FATAL_ERROR "SKSEMenuFramework.h not found. Download the official SKSE Menu Framework SDK header and place it in external/, or set SKSEMF_INCLUDE_DIR.")
endif()

target_include_directories(${PROJECT_NAME} PRIVATE src "${SKSEMF_HEADER_DIR}")

target_compile_definitions(${PROJECT_NAME} PRIVATE
    _UNICODE
    UNICODE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
    _ITERATOR_DEBUG_LEVEL=0
)

if(MSVC)
    target_compile_options(${PROJECT_NAME} PRIVATE /W4 /permissive- /Zc:preprocessor /utf-8)
endif()

if(DEFINED ENV{SKYRIM_MODS_FOLDER})
    set(DEPLOY_ROOT "$ENV{SKYRIM_MODS_FOLDER}/TMS_RMHeelFix")
    set(DEPLOY_PLUGIN_DIR "${DEPLOY_ROOT}/SKSE/Plugins")

    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "${DEPLOY_PLUGIN_DIR}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<TARGET_FILE:${PROJECT_NAME}>"
            "${DEPLOY_PLUGIN_DIR}/$<TARGET_FILE_NAME:${PROJECT_NAME}>"
        VERBATIM
    )
endif()
