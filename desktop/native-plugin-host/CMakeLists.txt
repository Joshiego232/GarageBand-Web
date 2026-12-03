cmake_minimum_required(VERSION 3.22)
project(GarageBandNativePluginHost VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(JUCE_SOURCE_DIR "" CACHE PATH "Optional path to an existing JUCE source checkout")
set(VST2_SDK_DIR "" CACHE PATH "Path to a separately licensed VST2 SDK")
option(DAW_ENABLE_VST2 "Enable legacy VST2 hosting (requires licensed SDK support)" OFF)

if(DAW_ENABLE_VST2 AND NOT EXISTS "${VST2_SDK_DIR}")
  message(FATAL_ERROR "VST2 hosting requires a valid, separately licensed VST2_SDK_DIR.")
endif()

if(JUCE_SOURCE_DIR AND EXISTS "${JUCE_SOURCE_DIR}/CMakeLists.txt")
  add_subdirectory("${JUCE_SOURCE_DIR}" "${CMAKE_BINARY_DIR}/JUCE")
else()
  include(FetchContent)
  FetchContent_Declare(
    juce
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.6
    GIT_SHALLOW TRUE
  )
  FetchContent_MakeAvailable(juce)
endif()

add_library(daw_plugin_host
  src/CrossPlatformPluginHost.cpp
  src/NativeHostUI.cpp
  src/TrackSignalChain.cpp
)
target_include_directories(daw_plugin_host PUBLIC include)
target_compile_definitions(daw_plugin_host
  PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_PLUGINHOST_VST3=1
    $<$<BOOL:${DAW_ENABLE_VST2}>:JUCE_PLUGINHOST_VST=1>
    $<$<PLATFORM_ID:Darwin>:JUCE_PLUGINHOST_AU=1>
)
target_link_libraries(daw_plugin_host
  PUBLIC
    juce::juce_audio_utils
    juce::juce_audio_processors
    juce::juce_gui_extra
)

if(DAW_ENABLE_VST2)
  target_include_directories(daw_plugin_host PRIVATE "${VST2_SDK_DIR}")
endif()

if(MSVC)
  target_compile_options(daw_plugin_host PRIVATE /W4 /permissive-)
else()
  target_compile_options(daw_plugin_host PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(daw_plugin_host_ui src/NativeHostApplication.cpp)
target_link_libraries(daw_plugin_host_ui PRIVATE daw_plugin_host juce::juce_gui_extra)
