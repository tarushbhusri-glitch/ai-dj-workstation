# AI DJ Workstation - top-level build
# Windows desktop DJ application with an AI DJ (see README.md and docs/)
cmake_minimum_required(VERSION 3.22)

project(AiDjWorkstation
    VERSION 1.1.0
    DESCRIPTION "AI-powered DJ workstation"
    LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Ship a self-contained Windows .exe (no VC++ redistributable needed).
# Must be set before any target (including JUCE and Catch2) is created.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

option(AIDJ_BUILD_TESTS "Build the unit/integration test suite" ON)
option(AIDJ_BUILD_TOOLS "Build command-line tools (aidj_playcheck, aidj_analyze, aidj_automix)" ON)
option(AIDJ_ENABLE_LTO "Link-time optimisation for release builds" ON)
set(AIDJ_UPDATE_FEED_URL "" CACHE STRING
    "HTTPS URL of the update manifest (JSON). Empty = no update checks in this build.")

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(AidjDependencies)   # JUCE (+ Catch2 when tests are enabled)
include(AidjWarnings)

add_subdirectory(src/core)    # Pure C++20, no JUCE: shared business logic
add_subdirectory(src/data)    # SQLite persistence (pure C++)
add_subdirectory(src/analysis) # Music intelligence DSP (pure C++)
add_subdirectory(src/brain)   # AI DJ decisions: compatibility, selection, transition plans (pure C++)
add_subdirectory(src/audio)   # JUCE-backed audio engine
add_subdirectory(src/control) # DJ control layer and background services
add_subdirectory(src/app)     # Desktop GUI application

if(AIDJ_BUILD_TOOLS)
    add_subdirectory(src/tools)
endif()

if(AIDJ_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
