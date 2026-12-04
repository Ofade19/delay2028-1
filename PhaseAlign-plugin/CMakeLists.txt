cmake_minimum_required(VERSION 3.22)
project(PHASEALIGN VERSION 1.0.0 LANGUAGES C CXX)

# ---- CHANGE THIS for each new build (file name, host list name, tag on the panel) ----
set(PA_TAG "v1")

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")
set_property(GLOBAL PROPERTY USE_FOLDERS YES)

# framework-free engine tests: double (plugin) and float (Daisy / Raspberry Pi)
add_executable(core_test tests/core_test.cpp)
target_include_directories(core_test PRIVATE Source)
add_executable(core_test_float tests/core_test.cpp)
target_include_directories(core_test_float PRIVATE Source)
target_compile_definitions(core_test_float PRIVATE PA_REAL=float)
if(NOT MSVC)
    target_compile_options(core_test PRIVATE -O2 -Wall -Wextra)
    target_compile_options(core_test_float PRIVATE -O2 -Wall -Wextra)
endif()

option(PA_BUILD_PLUGIN "Build the plugin (downloads JUCE)" ON)
option(PA_LV2 "Also build an LV2 version" OFF)
if(PA_BUILD_PLUGIN)
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.6
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)

    set(PA_FORMATS VST3 Standalone)
    if(PA_LV2)
        list(APPEND PA_FORMATS LV2)
    endif()

    juce_add_plugin(PhaseAlign
        COMPANY_NAME "MIASS"
        PLUGIN_NAME "Phase Align ${PA_TAG}"
        PRODUCT_NAME "PhaseAlign_${PA_TAG}"
        BUNDLE_ID com.miass.phasealign
        PLUGIN_MANUFACTURER_CODE Miss
        PLUGIN_CODE PhAl
        FORMATS ${PA_FORMATS}
        IS_SYNTH FALSE
        NEEDS_MIDI_INPUT FALSE
        NEEDS_MIDI_OUTPUT FALSE
        IS_MIDI_EFFECT FALSE
        COPY_PLUGIN_AFTER_BUILD FALSE
        VST3_CATEGORIES Fx Analyzer
        LV2URI https://miass.example/plugins/phasealign)

    target_sources(PhaseAlign PRIVATE
        Source/PluginProcessor.cpp Source/PluginProcessor.h
        Source/PluginEditor.cpp Source/PluginEditor.h
        Source/KeyCheck.h Source/dsp/PhaseCore.h Source/dsp/PhaseCoefs.h)

    target_compile_definitions(PhaseAlign PUBLIC
        PA_BUILD_TAG="${PA_TAG}"
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0)

    target_link_libraries(PhaseAlign
        PRIVATE juce::juce_audio_utils
        PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)
endif()
