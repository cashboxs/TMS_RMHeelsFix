# SPDX-License-Identifier: GPL-3.0-only
# Copyright (c) 2026 cashboxs (original material only)
# See ADDITIONAL_TERMS.md and THIRD_PARTY_NOTICES.md.
cmake_minimum_required(VERSION 3.24)

include(cmake/TMSModernCommonLib.cmake)
tms_check_modern_paths()
project(TMS_RMHeelFix VERSION 4.0.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY MultiThreadedDLL)
tms_import_commonlib()

add_library(${PROJECT_NAME} SHARED
    src/Config.cpp
    src/Config.h
    src/HeelFixManager.cpp
    src/HeelFixManager.h
    src/IntegratedKneeFix.cpp
    src/IntegratedKneeFix.h
    src/Logger.cpp
    src/Logger.h
    src/PCH.h
    src/RacePresets.cpp
    src/RacePresets.h
    src/RuntimeSupport.h
    src/SEPostAnimationProbe.cpp
    src/SEPostAnimationProbe.h
    src/SKEEInterface.cpp
    src/SKEEInterface.h
    src/SKEERotationCompat.h
    src/SKSEMenuFramework.h
    src/SittingEquipmentPolicy.h
    src/SittingExitHoldPolicy.h
    src/SittingGroundProbePolicy.h
    src/SittingPelvisBlendPolicy.h
    src/SittingSeatProbePolicy.h
    src/SittingSeatSolvePolicy.h
    src/StandingSurfaceProbePolicy.h
    src/StandingSurfaceSolvePolicy.h
    src/plugin.cpp
)
target_include_directories(${PROJECT_NAME} PRIVATE src)
target_link_libraries(${PROJECT_NAME} PRIVATE CommonLibSSE::CommonLibSSE)
target_precompile_headers(${PROJECT_NAME} PRIVATE src/PCH.h)
target_compile_definitions(${PROJECT_NAME} PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)
target_compile_options(${PROJECT_NAME} PRIVATE /W4 /permissive- /Zc:preprocessor /utf-8)

file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/modern-target-audit.txt" CONTENT
    "Configuration=$<CONFIG>\nCommonLibImported=TRUE\nCommonLib=$<TARGET_FILE:CommonLibSSE>\nDefinitions=$<TARGET_PROPERTY:CommonLibSSE,INTERFACE_COMPILE_DEFINITIONS>\nIncludes=$<TARGET_PROPERTY:CommonLibSSE,INTERFACE_INCLUDE_DIRECTORIES>\nLinkLibraries=$<TARGET_PROPERTY:CommonLibSSE,INTERFACE_LINK_LIBRARIES>\n")
