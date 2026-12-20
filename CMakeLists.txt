cmake_minimum_required(VERSION 3.22)
project(FRTSStem VERSION 1.0.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "")

include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.4
    GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)

juce_add_binary_data(FRTSAssets SOURCES
    assets/mark.png)

juce_add_plugin(FRTSStem
    COMPANY_NAME "FRTS"
    BUNDLE_ID "com.frtsaudio.frtsstem"
    PLUGIN_MANUFACTURER_CODE Frts
    PLUGIN_CODE Fstm
    FORMATS VST3
    PRODUCT_NAME "FRTS Stem"
    VERSION 1.0.1
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Fx)

target_sources(FRTSStem PRIVATE
    src/PluginProcessor.cpp
    src/PluginEditor.cpp
    src/dsp/TempoKey.cpp)

target_include_directories(FRTSStem PRIVATE src)

if (MSVC)
    # the whole UI is Arabic: source and execution charset must both be UTF-8
    target_compile_options(FRTSStem PRIVATE /utf-8)
endif()

target_compile_definitions(FRTSStem PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_REPORT_APP_USAGE=0
    FRTS_VERSION="1.0.1")

target_link_libraries(FRTSStem PRIVATE
    FRTSAssets
    juce::juce_audio_utils
    juce::juce_dsp
    PUBLIC
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags
    juce::juce_recommended_warning_flags)
