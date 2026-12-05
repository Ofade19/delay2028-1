cmake_minimum_required(VERSION 3.22)
project(ROOMANALYZER VERSION 1.0.0 LANGUAGES C CXX)

# ---- CHANGE THIS for each new build (file name and the tag on the panel) ----
set(RA_TAG "v3")

# Windows: build the Visual C++ runtime into the exe, so it runs on a PC that does not have the redistributable installed
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set_property(GLOBAL PROPERTY USE_FOLDERS YES)

# framework-free engine tests: double and single precision (what a Raspberry Pi / Daisy build would use)
add_executable(core_test tests/core_test.cpp)
target_include_directories(core_test PRIVATE Source)
add_executable(core_test_float tests/core_test.cpp)
target_include_directories(core_test_float PRIVATE Source)
target_compile_definitions(core_test_float PRIVATE RA_REAL=float)
if(NOT MSVC)
    target_compile_options(core_test PRIVATE -O2 -Wall -Wextra)
    target_compile_options(core_test_float PRIVATE -O2 -Wall -Wextra)
else()
    target_compile_options(core_test PRIVATE /O2)
    target_compile_options(core_test_float PRIVATE /O2)
endif()

option(RA_BUILD_APP "Build the standalone app (downloads JUCE)" ON)
set(RA_ASIO_SDK "" CACHE PATH "Optional: folder of the Steinberg ASIO SDK (adds the ASIO driver type on Windows)")
if(RA_BUILD_APP)
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.6
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)

    juce_add_gui_app(RoomAnalyzer
        PRODUCT_NAME "RoomAnalyzer_${RA_TAG}"
        COMPANY_NAME "MIASS"
        VERSION 1.0.0)

    target_sources(RoomAnalyzer PRIVATE
        Source/Main.cpp
        Source/MainComponent.cpp Source/MainComponent.h
        Source/AppEngine.h Source/KeyCheck.h
        Source/dsp/RaCore.h)

    target_compile_definitions(RoomAnalyzer PRIVATE
        RA_REAL=float
        RA_BUILD_TAG="${RA_TAG}"
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0)

    if(RA_ASIO_SDK AND EXISTS "${RA_ASIO_SDK}/common/iasiodrv.h")
        target_compile_definitions(RoomAnalyzer PRIVATE JUCE_ASIO=1)
        target_include_directories(RoomAnalyzer PRIVATE "${RA_ASIO_SDK}/common" "${RA_ASIO_SDK}/host" "${RA_ASIO_SDK}/host/pc")
    endif()

    target_link_libraries(RoomAnalyzer
        PRIVATE juce::juce_audio_utils
        PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)
endif()
