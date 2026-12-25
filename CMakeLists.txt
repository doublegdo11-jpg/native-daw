cmake_minimum_required(VERSION 3.22)
project(NativeDaw VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ---- Core library: model + engine, no JUCE / OS dependency ----
add_library(daw_core STATIC
    src/core/Model.cpp
    src/core/Engine.cpp
    src/core/Json.cpp
    src/core/Bridge.cpp
)
target_include_directories(daw_core PUBLIC src)

enable_testing()
add_executable(test_core tests/test_core.cpp)
target_link_libraries(test_core PRIVATE daw_core)
add_test(NAME core COMMAND test_core)
add_executable(test_bridge tests/test_bridge.cpp)
target_link_libraries(test_bridge PRIVATE daw_core)
add_test(NAME bridge COMMAND test_bridge)

# ---- JUCE app layer (Windows/macOS/Linux desktop) ----
# Off by default so the core builds anywhere. Enable with:
#   cmake -B build -DDAW_BUILD_APP=ON
# JUCE is fetched at configure time (needs network on first build).
option(DAW_BUILD_APP "Build the JUCE desktop app" OFF)
if(DAW_BUILD_APP)
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.6
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)

    juce_add_gui_app(NativeDawApp
        PRODUCT_NAME "NativeDaw"
        COMPANY_NAME "sakijun"
        BUNDLE_ID "jp.sakijun.nativedaw")
    target_sources(NativeDawApp PRIVATE src/app/Main.cpp)
    juce_generate_juce_header(NativeDawApp)
    target_compile_definitions(NativeDawApp PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_PLUGINHOST_VST3=1
        JUCE_PLUGINHOST_LV2=0)
    target_link_libraries(NativeDawApp PRIVATE
        daw_core
        juce::juce_audio_devices
        juce::juce_audio_processors
        juce::juce_audio_utils
        juce::juce_gui_extra
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)
endif()
