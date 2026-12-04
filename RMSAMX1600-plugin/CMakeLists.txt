cmake_minimum_required(VERSION 3.22)
project(RMSAMX1600 VERSION 1.0.0 LANGUAGES C CXX)

# ---- CHANGE THIS for each new build (file name, host list name, tag on the panel) ----
set(RM_TAG "v1")

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")
set_property(GLOBAL PROPERTY USE_FOLDERS YES)

# framework-free engine tests: double (plugin) and float (Daisy / Raspberry Pi)
add_executable(core_test tests/core_test.cpp)
target_include_directories(core_test PRIVATE Source)
add_executable(core_test_float tests/core_test.cpp)
target_include_directories(core_test_float PRIVATE Source)
target_compile_definitions(core_test_float PRIVATE RMX_REAL=float)
if(NOT MSVC)
    target_compile_options(core_test PRIVATE -O2 -Wall -Wextra)
    target_compile_options(core_test_float PRIVATE -O2 -Wall -Wextra)
endif()

option(RM_BUILD_PLUGIN "Build the plugin (downloads JUCE)" ON)
option(RM_LV2 "Also build an LV2 version" OFF)
if(RM_BUILD_PLUGIN)
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.6
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)

    set(RM_FORMATS VST3 Standalone)
    if(RM_LV2)
        list(APPEND RM_FORMATS LV2)
    endif()

    juce_add_plugin(RMSAMX1600
        COMPANY_NAME "MIASS"
        PLUGIN_NAME "RMS AMX1600 ${RM_TAG}"
        PRODUCT_NAME "RMSAMX1600_${RM_TAG}"
        BUNDLE_ID com.miass.rmsamx1600
        PLUGIN_MANUFACTURER_CODE Miss
        PLUGIN_CODE Rmx1
        FORMATS ${RM_FORMATS}
        IS_SYNTH FALSE
        NEEDS_MIDI_INPUT FALSE
        NEEDS_MIDI_OUTPUT FALSE
        IS_MIDI_EFFECT FALSE
        COPY_PLUGIN_AFTER_BUILD FALSE
        VST3_CATEGORIES Fx Reverb
        LV2URI https://miass.example/plugins/rmsamx1600)

    target_sources(RMSAMX1600 PRIVATE
        Source/PluginProcessor.cpp Source/PluginProcessor.h
        Source/PluginEditor.cpp Source/PluginEditor.h
        Source/KeyCheck.h Source/dsp/RmxCore.h)

    target_compile_definitions(RMSAMX1600 PUBLIC
        RM_BUILD_TAG="${RM_TAG}"
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0)

    target_link_libraries(RMSAMX1600
        PRIVATE juce::juce_audio_utils
        PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)
endif()
