cmake_minimum_required(VERSION 3.22)
project(PCM60 VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")
set_property(GLOBAL PROPERTY USE_FOLDERS YES)

# ---- the framework-free engine tests (no JUCE needed) -------------------------------------------------
#   core_test        double precision (what the plugin uses)
#   core_test_float  single precision (what a Daisy / small board would use)
add_executable(core_test tests/core_test.cpp)
target_include_directories(core_test PRIVATE Source)
add_executable(core_test_float tests/core_test.cpp)
target_include_directories(core_test_float PRIVATE Source)
target_compile_definitions(core_test_float PRIVATE PCM_REAL=float)
if(NOT MSVC)
    target_compile_options(core_test PRIVATE -O2 -Wall -Wextra)
    target_compile_options(core_test_float PRIVATE -O2 -Wall -Wextra)
endif()

# ---- the plugin ----------------------------------------------------------------------------------------
option(PCM_BUILD_PLUGIN "Build the plugin (downloads JUCE)" ON)
option(PCM_LV2 "Also build an LV2 version" OFF)
if(PCM_BUILD_PLUGIN)
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.6
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)

    set(PCM_FORMATS VST3 Standalone)
    if(PCM_LV2)
        list(APPEND PCM_FORMATS LV2)
    endif()

    juce_add_plugin(PCM60
        COMPANY_NAME "MIASS"
        PRODUCT_NAME "PCM60"
        BUNDLE_ID com.miass.pcm60
        PLUGIN_MANUFACTURER_CODE Miss
        PLUGIN_CODE Pcm6
        FORMATS ${PCM_FORMATS}
        IS_SYNTH FALSE
        NEEDS_MIDI_INPUT FALSE
        NEEDS_MIDI_OUTPUT FALSE
        IS_MIDI_EFFECT FALSE
        COPY_PLUGIN_AFTER_BUILD FALSE
        VST3_CATEGORIES Fx Reverb
        LV2URI https://miass.example/plugins/pcm60)

    target_sources(PCM60 PRIVATE
        Source/PluginProcessor.cpp
        Source/PluginProcessor.h
        Source/PluginEditor.cpp
        Source/PluginEditor.h
        Source/dsp/PcmCore.h)

    target_compile_definitions(PCM60 PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0)

    target_link_libraries(PCM60
        PRIVATE
            juce::juce_audio_utils
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_lto_flags
            juce::juce_recommended_warning_flags)
endif()
