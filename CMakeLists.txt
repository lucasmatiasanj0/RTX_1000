cmake_minimum_required(VERSION 3.22)

project(RTX1000 VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(RTX_BUILD_PLUGIN "Build the JUCE Standalone app and VST3 (downloads JUCE)" ON)
option(RTX_BUILD_TESTS  "Build the DSP unit tests (no JUCE needed)" ON)
option(RTX_WITH_LINK    "Follow rekordbox's tempo and beat via Ableton Link (downloads Link)" ON)
set(RTX_ASIO_SDK_DIR "" CACHE PATH "Path to the Steinberg ASIO SDK (folder containing common/iasiodrv.h). Enables ASIO on Windows.")

# ------------------------------------------------------------------ DSP core
# Pure C++, no JUCE: shared by the app, the VST3 and the tests.
add_library(rtx_engine STATIC
    src/engine/Engine.cpp
    src/fx/IsolateFx.cpp
    src/fx/SceneFx.cpp
    src/fx/XPadFx.cpp
    src/fx/ReleaseFx.cpp)
target_include_directories(rtx_engine PUBLIC src)
target_compile_features(rtx_engine PUBLIC cxx_std_20)
set_target_properties(rtx_engine PROPERTIES POSITION_INDEPENDENT_CODE ON) # linked into the VST3 shared library

if(MSVC)
    target_compile_options(rtx_engine PRIVATE /W4 /fp:precise)
else()
    target_compile_options(rtx_engine PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wno-sign-conversion)
endif()

# ------------------------------------------------------------------ Tests
if(RTX_BUILD_TESTS)
    enable_testing()
    add_executable(rtx_tests
        tests/main.cpp
        tests/DspTests.cpp
        tests/DspTests2.cpp
    tests/SceneFxTests.cpp
    tests/IsolateFxTests.cpp
    tests/XPadFxTests.cpp
    tests/ReleaseFxTests.cpp
    tests/SyncTests.cpp
    tests/MidiControlTests.cpp
    tests/EngineTests.cpp)
    target_link_libraries(rtx_tests PRIVATE rtx_engine)
    add_test(NAME rtx_tests COMMAND rtx_tests)
endif()

# ------------------------------------------------------------------ App + VST3
if(RTX_BUILD_PLUGIN)
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        8.0.9
        GIT_SHALLOW    ON)
    FetchContent_MakeAvailable(JUCE)

    juce_add_plugin(RTX1000
        COMPANY_NAME                "RTX Audio"
        PRODUCT_NAME                "RTX-1000"
        BUNDLE_ID                   "com.rtxaudio.rtx1000"
        PLUGIN_MANUFACTURER_CODE    Rtxa
        PLUGIN_CODE                 Rx1k
        FORMATS                     Standalone VST3
        IS_SYNTH                    FALSE
        NEEDS_MIDI_INPUT            TRUE
        NEEDS_MIDI_OUTPUT           FALSE
        IS_MIDI_EFFECT              FALSE
        EDITOR_WANTS_KEYBOARD_FOCUS TRUE
        COPY_PLUGIN_AFTER_BUILD     FALSE
        VST3_CATEGORIES             Fx)

    target_sources(RTX1000 PRIVATE
        src/plugin/PluginProcessor.cpp
        src/plugin/PluginEditor.cpp)

    target_compile_definitions(RTX1000 PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_WASAPI=1
        JUCE_DIRECTSOUND=0)

    if(WIN32 AND RTX_ASIO_SDK_DIR)
        if(NOT EXISTS "${RTX_ASIO_SDK_DIR}/common/iasiodrv.h")
            message(FATAL_ERROR "RTX_ASIO_SDK_DIR does not look like the ASIO SDK: ${RTX_ASIO_SDK_DIR}")
        endif()
        message(STATUS "RTX-1000: ASIO enabled (${RTX_ASIO_SDK_DIR})")
        target_compile_definitions(RTX1000 PUBLIC JUCE_ASIO=1)
        target_include_directories(RTX1000 PUBLIC "${RTX_ASIO_SDK_DIR}/common")
    elseif(WIN32)
        message(WARNING "RTX-1000: building without ASIO (WASAPI only). Set RTX_ASIO_SDK_DIR to enable ASIO.")
    endif()

    target_link_libraries(RTX1000
        PRIVATE
            rtx_engine
            juce::juce_audio_utils
            juce::juce_dsp
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_lto_flags
            juce::juce_recommended_warning_flags)

    # Ableton Link: rekordbox shares its master tempo and beat position over Link,
    # so the clock follows the track exactly and at once (blueprint section 5.5).
    # Link is GPLv2+ or Ableton's proprietary licence; see docs/ROADMAP.md.
    if(RTX_WITH_LINK)
        FetchContent_Declare(link
            GIT_REPOSITORY https://github.com/Ableton/link.git
            GIT_TAG        Link-3.1.5
            GIT_SHALLOW    ON
            GIT_SUBMODULES modules/asio-standalone
            SOURCE_SUBDIR  do-not-add-subdirectory) # only the headers and the config are used
        FetchContent_MakeAvailable(link)
        include("${link_SOURCE_DIR}/AbletonLinkConfig.cmake")

        target_sources(RTX1000 PRIVATE src/plugin/LinkSync.cpp)
        target_compile_definitions(RTX1000 PUBLIC RTX_WITH_LINK=1)
        target_link_libraries(RTX1000 PRIVATE Ableton::Link)
        message(STATUS "RTX-1000: Ableton Link enabled")
    endif()

    if(RTX_BUILD_TESTS)
        # End-to-end controller test against the real processor (needs JUCE).
        add_executable(rtx_plugin_tests tests/PluginMidiTests.cpp)
        target_link_libraries(rtx_plugin_tests PRIVATE RTX1000 rtx_engine)
        # Same headers and settings as the plug-in code, without compiling JUCE a second time.
        target_include_directories(rtx_plugin_tests PRIVATE $<TARGET_PROPERTY:RTX1000,INCLUDE_DIRECTORIES>)
        target_compile_definitions(rtx_plugin_tests PRIVATE $<TARGET_PROPERTY:RTX1000,COMPILE_DEFINITIONS>)
        add_test(NAME rtx_plugin_tests COMMAND rtx_plugin_tests)
    endif()
endif()
