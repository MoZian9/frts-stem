cmake_minimum_required(VERSION 3.22)
project(FRTSStem VERSION 1.5.11 LANGUAGES C CXX)

# The version the module reports. A test build can override it so the update
# round trip can be proven with a genuinely newer module instead of the same one.
set(FRTS_BUILD_VERSION "${PROJECT_VERSION}" CACHE STRING "version this build reports")
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "")

# The module must load on a machine with no VC++ redistributable installed: a
# host's scanner runs in its own environment, and a missing msvcp140.dll is a
# module that cannot load. The static runtime removes that dependency entirely.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>" CACHE STRING "" FORCE)

include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.4
    GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)

juce_add_binary_data(FRTSAssets SOURCES
    assets/mark.png
    assets/cherries.png)

juce_add_plugin(FRTSStem
    COMPANY_NAME "FRTS Audio Labs"
    BUNDLE_ID "com.frtsaudiolabs.bimbostem"
    PLUGIN_MANUFACTURER_CODE Frts
    PLUGIN_CODE Fstm
    # the same engine and the same window ship two ways: the module for a host,
    # and an application for a machine with no host. JUCE's standalone wrapper
    # hosts this very processor and editor, so the two cannot drift apart.
    FORMATS VST3 Standalone
    PRODUCT_NAME "Bimbo Stem"
    VERSION ${FRTS_BUILD_VERSION}
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Fx)

# ---- ONNX Runtime, for the separation engine --------------------------------
set(FRTS_ORT_VERSION "1.20.1")
if (WIN32)
    set(FRTS_ORT_DIR "${CMAKE_BINARY_DIR}/onnxruntime")
    if (NOT EXISTS "${FRTS_ORT_DIR}/include/onnxruntime_cxx_api.h")
        message(STATUS "downloading ONNX Runtime ${FRTS_ORT_VERSION}")
        file(DOWNLOAD
            "https://github.com/microsoft/onnxruntime/releases/download/v${FRTS_ORT_VERSION}/onnxruntime-win-x64-${FRTS_ORT_VERSION}.zip"
            "${CMAKE_BINARY_DIR}/ort.zip" SHOW_PROGRESS)
        file(ARCHIVE_EXTRACT INPUT "${CMAKE_BINARY_DIR}/ort.zip" DESTINATION "${CMAKE_BINARY_DIR}/ortx")
        file(RENAME "${CMAKE_BINARY_DIR}/ortx/onnxruntime-win-x64-${FRTS_ORT_VERSION}" "${FRTS_ORT_DIR}")
    endif()
endif()

file(GLOB FRTS_ED25519 third_party/ed25519/*.c)

target_sources(FRTSStem PRIVATE
    src/PluginProcessor.cpp
    src/PluginEditor.cpp
    src/ui/MelodyPanel.cpp
    src/ui/MatchPanel.cpp
    src/dsp/TempoKey.cpp
    src/dsp/ModelAnalyser.cpp
    src/dsp/Separator.cpp
    src/dsp/Transposer.cpp
    src/dsp/Match.cpp
    src/dsp/Range.cpp
    src/dsp/OrtRuntime.cpp
    src/update/Updater.cpp
    ${FRTS_ED25519})

target_include_directories(FRTSStem PRIVATE
    src
    third_party/demucs/include
    third_party/ed25519
    third_party/signalsmith-stretch
    third_party/signalsmith-linear/include)

if (WIN32)
    target_include_directories(FRTSStem PRIVATE "${FRTS_ORT_DIR}/include")

    # The runtime DLL must sit beside the plugin module inside the bundle.
    # The path is spelled out: $<TARGET_FILE_DIR:FRTSStem> for a JUCE VST3 target
    # is not the inner Contents/x86_64-win folder, and the DLL ended up nowhere
    # the installer could see, which made every shipped plugin fail to load.
    set(FRTS_VST3_INNER
        "${CMAKE_BINARY_DIR}/FRTSStem_artefacts/$<CONFIG>/VST3/Bimbo Stem.vst3/Contents/x86_64-win")

    add_custom_command(TARGET FRTSStem POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "${FRTS_VST3_INNER}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${FRTS_ORT_DIR}/lib/onnxruntime.dll" "${FRTS_VST3_INNER}/onnxruntime.dll"
        COMMENT "copying onnxruntime.dll into the VST3 bundle")

    # The application needs the same runtime beside it. Without it the standalone
    # opens and then cannot separate anything, which looks like a broken app rather
    # than a missing file.
    add_custom_command(TARGET FRTSStem POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${FRTS_ORT_DIR}/lib/onnxruntime.dll" "$<TARGET_FILE_DIR:FRTSStem_Standalone>/onnxruntime.dll"
        COMMENT "copying onnxruntime.dll beside the standalone")
endif()

# ---- the update helper ------------------------------------------------------
# A tiny Win32 program, no JUCE: it waits for the host process to exit, keeps the
# build it replaces, and runs the setup silently. It is the only part of the
# update that needs elevation, and it is installed next to the data, not the plugin.
if (WIN32)
    add_executable(FRTSStemUpdater src/updater/UpdaterMain.cpp)
    set_target_properties(FRTSStemUpdater PROPERTIES WIN32_EXECUTABLE TRUE OUTPUT_NAME "BimboStemUpdater")
    target_compile_definitions(FRTSStemUpdater PRIVATE UNICODE _UNICODE)
    target_link_libraries(FRTSStemUpdater PRIVATE shell32)
endif()

if (MSVC)
    # the whole UI is Arabic: source and execution charset must both be UTF-8
    target_compile_options(FRTSStem PRIVATE /utf-8)
endif()

target_compile_definitions(FRTSStem PRIVATE
    # no link-time reference to onnxruntime.dll: the API table is handed over at
    # run time, by src/dsp/OrtRuntime.cpp
    ORT_API_MANUAL_INIT=1
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_REPORT_APP_USAGE=0
    FRTS_VERSION="${FRTS_BUILD_VERSION}")

target_link_libraries(FRTSStem PRIVATE
    FRTSAssets
    juce::juce_audio_utils
    juce::juce_dsp
    juce::juce_cryptography
    PUBLIC
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags
    juce::juce_recommended_warning_flags)


# ---- the window snapshot ----------------------------------------------------
# Not shipped: the window-shots job builds this to paint the real editor into
# PNGs, so what is shown to anyone is what the build draws rather than a drawing
# of what it was meant to draw. Off by default.
option(FRTS_BUILD_SHOT "Build the window snapshot tool" OFF)
if (FRTS_BUILD_SHOT AND WIN32)
    juce_add_console_app(FRTSSHot PRODUCT_NAME "FRTSSHot")

    target_sources(FRTSSHot PRIVATE
        tools/shot.cpp
        src/PluginProcessor.cpp
        src/PluginEditor.cpp
        src/ui/MelodyPanel.cpp
        src/ui/MatchPanel.cpp
        src/dsp/TempoKey.cpp
        src/dsp/ModelAnalyser.cpp
        src/dsp/Separator.cpp
        src/dsp/Transposer.cpp
        src/dsp/Match.cpp
        src/dsp/Range.cpp
        src/dsp/OrtRuntime.cpp
        src/update/Updater.cpp
        ${FRTS_ED25519})

    target_include_directories(FRTSSHot PRIVATE
        src
        third_party/demucs/include
        third_party/ed25519
        third_party/signalsmith-stretch
        third_party/signalsmith-linear/include
        "${FRTS_ORT_DIR}/include")

    target_compile_definitions(FRTSSHot PRIVATE
        ORT_API_MANUAL_INIT=1
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_DISPLAY_SPLASH_SCREEN=0
        JUCE_REPORT_APP_USAGE=0
        JUCE_STANDALONE_APPLICATION=1
        # the snapshot tool pumps the message loop while it waits for the analysis
        JUCE_MODAL_LOOPS_PERMITTED=1
        FRTS_VERSION="${FRTS_BUILD_VERSION}")

    target_link_libraries(FRTSSHot PRIVATE
        FRTSAssets
        juce::juce_audio_utils
        juce::juce_dsp
        juce::juce_cryptography)

    if (MSVC)
        target_compile_options(FRTSSHot PRIVATE /utf-8)
    endif()

    # The standalone must never pass its input through, and that is a claim worth a
    # test rather than a reading of the code.
    juce_add_console_app(FRTSSmoke PRODUCT_NAME "FRTSSmoke")
    target_sources(FRTSSmoke PRIVATE
        tools/standalone_smoke.cpp
        src/PluginProcessor.cpp
        src/PluginEditor.cpp
        src/ui/MelodyPanel.cpp
        src/ui/MatchPanel.cpp
        src/dsp/TempoKey.cpp
        src/dsp/ModelAnalyser.cpp
        src/dsp/Separator.cpp
        src/dsp/Transposer.cpp
        src/dsp/Match.cpp
        src/dsp/Range.cpp
        src/dsp/OrtRuntime.cpp
        src/update/Updater.cpp
        ${FRTS_ED25519})

    target_include_directories(FRTSSmoke PRIVATE
        src
        third_party/demucs/include
        third_party/ed25519
        third_party/signalsmith-stretch
        third_party/signalsmith-linear/include
        "${FRTS_ORT_DIR}/include")

    target_compile_definitions(FRTSSmoke PRIVATE
        ORT_API_MANUAL_INIT=1
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_DISPLAY_SPLASH_SCREEN=0
        JUCE_REPORT_APP_USAGE=0
        JUCE_STANDALONE_APPLICATION=1
        FRTS_VERSION="${FRTS_BUILD_VERSION}")

    target_link_libraries(FRTSSmoke PRIVATE
        FRTSAssets
        juce::juce_audio_utils
        juce::juce_dsp
        juce::juce_cryptography)

    if (MSVC)
        target_compile_options(FRTSSmoke PRIVATE /utf-8)
    endif()

    # the analysis models are loaded through onnxruntime, which must sit beside the
    # executable the same way it sits beside the plugin module
    add_custom_command(TARGET FRTSSHot POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${FRTS_ORT_DIR}/lib/onnxruntime.dll" "$<TARGET_FILE_DIR:FRTSSHot>"
        COMMENT "copying onnxruntime.dll beside the snapshot tool")
endif()

# ---- the measurement front end ----------------------------------------------
# Not part of a build and not installed: the `separation-sdr` job compiles this to
# score a model against reference stems. It is the same demucs library the plugin
# runs, so the number it produces is about the model, not about a second
# implementation of the pipeline. Off by default, so a release build is unchanged.
option(FRTS_BUILD_SDR_TOOL "Build the demucs-onnx front end used to measure separation" OFF)
if (FRTS_BUILD_SDR_TOOL AND WIN32)
    add_executable(demucs-onnx third_party/demucs/example_main.cpp)
    # the demucs headers are C++17 (nested namespaces, inline variables) and the
    # project only sets CXX_STANDARD_REQUIRED, so the standard is named here too
    set_target_properties(demucs-onnx PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
    target_include_directories(demucs-onnx PRIVATE
        third_party/demucs/include "${FRTS_ORT_DIR}/include")
    target_link_libraries(demucs-onnx PRIVATE "${FRTS_ORT_DIR}/lib/onnxruntime.lib")
    if (MSVC)
        target_compile_options(demucs-onnx PRIVATE /utf-8)
    endif()
    # the range measurement rides with the separation measurement: the stems it
    # scores are the same stems the range code has to read
    add_executable(range_cli tools/range_cli.cpp src/dsp/Range.cpp)
    target_include_directories(range_cli PRIVATE src)
    set_target_properties(range_cli PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)

    add_custom_command(TARGET demucs-onnx POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${FRTS_ORT_DIR}/lib/onnxruntime.dll" "$<TARGET_FILE_DIR:demucs-onnx>"
        COMMENT "copying onnxruntime.dll beside the measurement front end")
endif()

# ---- the chord measurement --------------------------------------------------
# Not part of a build: the chords-eval job compiles this to score the detector on
# audio whose harmony is known from its MIDI. Same detector the plugin runs.
option(FRTS_BUILD_CHORD_TOOL "Build the chord tool used to measure detection" OFF)
if (FRTS_BUILD_CHORD_TOOL)
    add_executable(chords_cli tools/chords_cli.cpp src/dsp/Chords.cpp)
    target_include_directories(chords_cli PRIVATE src)
    set_target_properties(chords_cli PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
endif()
