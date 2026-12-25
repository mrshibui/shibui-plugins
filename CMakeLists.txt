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

# All plug-ins, or only some: cmake -B build -DSHIBUI_PLUGINS="canon;morph" (folders in plugins/).
set(SHIBUI_PLUGINS "" CACHE STRING "Plug-ins to build; empty for all")
file(GLOB plugin_files RELATIVE ${CMAKE_CURRENT_SOURCE_DIR}/plugins CONFIGURE_DEPENDS plugins/*/CMakeLists.txt)
list(TRANSFORM plugin_files REPLACE "/CMakeLists.txt$" "")
foreach(plugin IN LISTS SHIBUI_PLUGINS)
    if(NOT plugin IN_LIST plugin_files)
        message(FATAL_ERROR "There is no plugins/${plugin}")
    endif()
endforeach()
foreach(plugin IN LISTS plugin_files)
    if(NOT SHIBUI_PLUGINS OR plugin IN_LIST SHIBUI_PLUGINS)
        add_subdirectory(plugins/${plugin})
    endif()
endforeach()
