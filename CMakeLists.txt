cmake_minimum_required(VERSION 3.24)

# Universal binary (Apple Silicon + Intel). Must be set before project().
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Oldest supported macOS")
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "macOS architectures")
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

project(ShibuiPlugins VERSION 0.1.0 LANGUAGES C CXX)
if(APPLE)
    enable_language(OBJC OBJCXX)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)

# JUCE is used under the AGPLv3 (see README, "Licence"). The version is pinned.
include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        9.0.7
    GIT_SHALLOW    TRUE
    GIT_PROGRESS   TRUE)
FetchContent_MakeAvailable(JUCE)

include(cmake/ShibuiPlugin.cmake)

enable_testing()
add_subdirectory(shared)
add_subdirectory(plugins/midi-loop-guard)
add_subdirectory(plugins/orchestral-humanizer)
add_subdirectory(plugins/archive-sound)
add_subdirectory(plugins/total-recall)
add_subdirectory(plugins/kringloop)
add_subdirectory(plugins/divisi)
add_subdirectory(plugins/tape-loop)
add_subdirectory(plugins/canon)
add_subdirectory(plugins/adem)
add_subdirectory(plugins/dirigent)
add_subdirectory(plugins/articulation)
add_subdirectory(plugins/bevries)
add_subdirectory(plugins/kamer)
add_subdirectory(plugins/schaduw)
add_subdirectory(plugins/harmonie)
add_subdirectory(plugins/stemming)
add_subdirectory(plugins/bandrecorder)
add_subdirectory(plugins/ruimteplan)
add_subdirectory(plugins/partituur)
add_subdirectory(plugins/jv1080-editor)
add_subdirectory(plugins/pro800-randomizer)
add_subdirectory(plugins/pro800-editor)
add_subdirectory(plugins/morph)
add_subdirectory(plugins/tune-checker)
