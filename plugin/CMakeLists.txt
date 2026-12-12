cmake_minimum_required(VERSION 3.22)

project(MasterLink VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")

# Use a local JUCE checkout with -DJUCE_DIR=/path/to/JUCE, otherwise download it.
set(JUCE_DIR "" CACHE PATH "Path to a JUCE checkout")
if (JUCE_DIR)
    add_subdirectory(${JUCE_DIR} ${CMAKE_BINARY_DIR}/JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 9.0.7
        GIT_SHALLOW ON)
    FetchContent_MakeAvailable(JUCE)
endif()

# ---------------------------------------------------------------- streaming core
add_compile_definitions(MASTERLINK_VERSION="${PROJECT_VERSION}")

set(MASTERLINK_CORE_SOURCES
    Source/StreamEngine.cpp
    Source/WebSocketClient.cpp)
if (APPLE)
    list(APPEND MASTERLINK_CORE_SOURCES Source/WebSocketClient_mac.mm)
endif()

# ---------------------------------------------------------------- plugin
juce_add_plugin(MasterLink
    COMPANY_NAME "MasterLink"
    BUNDLE_ID "app.masterlink.plugin"
    PLUGIN_MANUFACTURER_CODE Mlnk
    PLUGIN_CODE Mstl
    FORMATS AU VST3
    PRODUCT_NAME "MasterLink"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE
    AU_MAIN_TYPE kAudioUnitType_Effect
    VST3_CATEGORIES Fx Tools)

target_sources(MasterLink PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    ${MASTERLINK_CORE_SOURCES})

target_compile_definitions(MasterLink PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(MasterLink
    PRIVATE juce::juce_audio_utils
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

if (APPLE)
    target_link_libraries(MasterLink PRIVATE "-framework Foundation")
endif()

# ---------------------------------------------------------------- test tool
# Streams a test tone through the same engine the plugin uses, without a DAW.
juce_add_console_app(masterlink_streamtest PRODUCT_NAME "masterlink_streamtest")
target_sources(masterlink_streamtest PRIVATE tests/StreamTest.cpp ${MASTERLINK_CORE_SOURCES})
target_include_directories(masterlink_streamtest PRIVATE Source)
target_compile_definitions(masterlink_streamtest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(masterlink_streamtest
    PRIVATE juce::juce_core juce::juce_events
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
if (APPLE)
    target_link_libraries(masterlink_streamtest PRIVATE "-framework Foundation")
endif()
