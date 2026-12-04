cmake_minimum_required(VERSION 3.22)
project(SOULCOLLECTOR VERSION 1.0.0 LANGUAGES C CXX)

# ---- CHANGE THIS for each new build (file name, Audacity list name, and the tag on the panel) ----
set(SC_TAG "v2")

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")
set_property(GLOBAL PROPERTY USE_FOLDERS YES)

# ---- the framework-free engine tests (no JUCE needed) -------------------------------------------------
#   core_test        double precision (what the plugin uses)
#   core_test_float  single precision (what a Daisy / Raspberry Pi build would use)
add_executable(core_test tests/core_test.cpp)
target_include_directories(core_test PRIVATE Source)
add_executable(core_test_float tests/core_test.cpp)
target_include_directories(core_test_float PRIVATE Source)
target_compile_definitions(core_test_float PRIVATE SC_REAL=float)
if(NOT MSVC)
    target_compile_options(core_test PRIVATE -O2 -Wall -Wextra)
    target_compile_options(core_test_float PRIVATE -O2 -Wall -Wextra)
endif()

# ---- the plugin ----------------------------------------------------------------------------------------
option(SC_BUILD_PLUGIN "Build the plugin (downloads JUCE)" ON)
option(SC_LV2 "Also build an LV2 version" OFF)
if(SC_BUILD_PLUGIN)
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.6
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)

    set(SC_FORMATS VST3 Standalone)
    if(SC_LV2)
        list(APPEND SC_FORMATS LV2)
    endif()

    juce_add_plugin(SoulCollector
        COMPANY_NAME "MIASS"
        PLUGIN_NAME "Soul Collector ${SC_TAG}"
        PRODUCT_NAME "SoulCollector_${SC_TAG}"
        BUNDLE_ID com.miass.soulcollector
        PLUGIN_MANUFACTURER_CODE Miss
        PLUGIN_CODE Soul
        FORMATS ${SC_FORMATS}
        IS_SYNTH FALSE
        NEEDS_MIDI_INPUT FALSE
        NEEDS_MIDI_OUTPUT FALSE
        IS_MIDI_EFFECT FALSE
        COPY_PLUGIN_AFTER_BUILD FALSE
        VST3_CATEGORIES Fx Delay
        LV2URI https://miass.example/plugins/soulcollector)

    target_sources(SoulCollector PRIVATE
        Source/PluginProcessor.cpp
        Source/PluginProcessor.h
        Source/PluginEditor.cpp
        Source/PluginEditor.h
        Source/ReaperArt.h
        Source/KeyCheck.h
        Source/dsp/SoulCore.h)

    target_compile_definitions(SoulCollector PUBLIC
        SC_BUILD_TAG="${SC_TAG}"
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0)

    target_link_libraries(SoulCollector
        PRIVATE
            juce::juce_audio_utils
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_lto_flags
            juce::juce_recommended_warning_flags)
endif()
