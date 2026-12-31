cmake_minimum_required(VERSION 3.22)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version") # before project(), or the newest macOS wins
project(Topline VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release)
endif()

set(TOPLINE_JUCE_PATH "" CACHE PATH "Path to a JUCE checkout (optional; otherwise 8.0.9 is fetched)")
option(TOPLINE_INSTALL "Copy the plug-ins to ~/Library after a build" OFF)
option(TOPLINE_LTO "Link-time optimisation, for release builds" OFF)
if(TOPLINE_JUCE_PATH)
    add_subdirectory("${TOPLINE_JUCE_PATH}" juce EXCLUDE_FROM_ALL)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.9 GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

set(TOPLINE_FORMATS VST3 Standalone)
if(APPLE)
    list(APPEND TOPLINE_FORMATS AU)
endif()

# PLUGIN_CODE, PLUGIN_MANUFACTURER_CODE and BUNDLE_ID never change, even in a rename: projects find the plug-in by them.
juce_add_plugin(Topline
    PRODUCT_NAME "Topline"
    COMPANY_NAME "Fintonlabs"
    BUNDLE_ID "com.fintonlabs.topline"
    PLUGIN_MANUFACTURER_CODE Fntl
    PLUGIN_CODE Tpln
    FORMATS ${TOPLINE_FORMATS}
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT TRUE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD ${TOPLINE_INSTALL}
    VST3_CATEGORIES Instrument Synth
    AU_MAIN_TYPE kAudioUnitType_MusicDevice)

target_sources(Topline PRIVATE plugin/Processor.cpp plugin/Editor.cpp)
if(APPLE)
    target_sources(Topline PRIVATE plugin/ReduceMotion.mm)
endif()
juce_add_binary_data(ToplineData SOURCES assets/Barlow-Regular.ttf assets/Barlow-SemiBold.ttf)
target_include_directories(Topline PUBLIC core plugin)
target_compile_definitions(Topline PUBLIC
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(Topline
    PRIVATE juce::juce_audio_utils
    PUBLIC ToplineData juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
if(TOPLINE_LTO)
    target_link_libraries(Topline PUBLIC juce::juce_recommended_lto_flags)
endif()

enable_testing()
add_executable(topline_engine_tests tests/engine_tests.cpp)
target_include_directories(topline_engine_tests PRIVATE core)
add_test(NAME engine COMMAND topline_engine_tests)
juce_add_console_app(topline_plugin_tests PRODUCT_NAME "topline_plugin_tests")
target_sources(topline_plugin_tests PRIVATE tests/plugin_tests.cpp)
target_link_libraries(topline_plugin_tests PRIVATE Topline juce::juce_audio_utils)
add_test(NAME plugin COMMAND topline_plugin_tests)
