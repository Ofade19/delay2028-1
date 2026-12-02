cmake_minimum_required(VERSION 3.22)
project(SDE2028 VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")
set_property(GLOBAL PROPERTY USE_FOLDERS YES)

# ---- the framework-free engine test (no JUCE needed): cmake --build build --target core_test ---------------
add_executable(core_test tests/core_test.cpp)
target_include_directories(core_test PRIVATE Source)
if(NOT MSVC)
    target_compile_options(core_test PRIVATE -O2 -Wall -Wextra)
endif()

# ---- the plugin ----------------------------------------------------------------------------------------
option(SDE_BUILD_PLUGIN "Build the plugin (downloads JUCE)" ON)
option(SDE_LV2 "Also build an LV2 version" OFF)
if(SDE_BUILD_PLUGIN)
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.6
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)

    set(SDE_FORMATS VST3 Standalone)
    if(SDE_LV2)
        list(APPEND SDE_FORMATS LV2)
    endif()

    juce_add_plugin(SDE2028
        COMPANY_NAME "MIASS"
        PRODUCT_NAME "SDE2028"
        BUNDLE_ID com.miass.sde2028
        PLUGIN_MANUFACTURER_CODE Miss
        PLUGIN_CODE Sde8
        FORMATS ${SDE_FORMATS}
        IS_SYNTH FALSE
        NEEDS_MIDI_INPUT FALSE
        NEEDS_MIDI_OUTPUT FALSE
        IS_MIDI_EFFECT FALSE
        COPY_PLUGIN_AFTER_BUILD FALSE
        VST3_CATEGORIES Fx Delay
        LV2URI https://miass.example/plugins/sde2028)

    target_sources(SDE2028 PRIVATE
        Source/PluginProcessor.cpp
        Source/PluginProcessor.h
        Source/PluginEditor.cpp
        Source/PluginEditor.h
        Source/dsp/SdeCore.h)

    target_compile_definitions(SDE2028 PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0)

    target_link_libraries(SDE2028
        PRIVATE
            juce::juce_audio_utils
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_lto_flags
            juce::juce_recommended_warning_flags)
endif()
