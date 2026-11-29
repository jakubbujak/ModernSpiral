cmake_minimum_required(VERSION 3.22)

# Must be set before project() so the compiler checks use them.
set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "Minimum macOS version")
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "macOS architectures (universal by default)")

project(ModernSpiral VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(MSVC)
    # Static runtime: the plugin loads in any host without a VC++ redistributable.
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

# ---------------------------------------------------------------------------
# JUCE: use a local checkout when given (-DMODERNSPIRAL_JUCE_DIR=...), otherwise fetch it.
# ---------------------------------------------------------------------------
set(MODERNSPIRAL_JUCE_DIR "" CACHE PATH "Path to an existing JUCE 8 checkout (optional)")
if(MODERNSPIRAL_JUCE_DIR)
    add_subdirectory("${MODERNSPIRAL_JUCE_DIR}" "${CMAKE_BINARY_DIR}/JUCE" EXCLUDE_FROM_ALL)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        8.0.12
        GIT_SHALLOW    TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

option(MODERNSPIRAL_BUILD_TESTS "Build the bit-exact pass-through test" ON)

set(SPIRAL_FORMATS VST3 Standalone)
if(APPLE)
    list(APPEND SPIRAL_FORMATS AU)
endif()
if(UNIX AND NOT APPLE)
    list(APPEND SPIRAL_FORMATS LV2)
endif()

juce_add_plugin(ModernSpiral
    COMPANY_NAME                "ModernSpiral"
    COMPANY_WEBSITE             ""
    BUNDLE_ID                   "com.modernspiral.spiral"
    PLUGIN_MANUFACTURER_CODE    Mspr
    PLUGIN_CODE                 Spir
    PRODUCT_NAME                "Modern Spiral"
    DESCRIPTION                 "Pitch spiral spectrum analyser (bit-exact pass-through)"
    FORMATS                     ${SPIRAL_FORMATS}
    IS_SYNTH                    FALSE
    NEEDS_MIDI_INPUT            FALSE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD     FALSE
    VST3_CATEGORIES             Fx Analyzer
    AU_MAIN_TYPE                kAudioUnitType_Effect
    LV2URI                      "urn:modernspiral:spiral"
    HARDENED_RUNTIME_ENABLED    TRUE
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT  "Modern Spiral (standalone) visualises the selected audio input.")

set(SPIRAL_SOURCES
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/SpiralAnalyzer.cpp
    Source/SpiralGL.cpp
    Source/ColourScience.cpp)

target_sources(ModernSpiral PRIVATE ${SPIRAL_SOURCES})
target_include_directories(ModernSpiral PRIVATE Source)

target_compile_definitions(ModernSpiral PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_REPORT_APP_USAGE=0
    JUCE_SILENCE_XCODE_15_LINKER_WARNING=1)

target_link_libraries(ModernSpiral
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
        juce::juce_opengl
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# ---------------------------------------------------------------------------
# Test: feeds random/denormal/NaN/inf float and double buffers through the processor and
# requires output == input bit for bit.
# ---------------------------------------------------------------------------
if(MODERNSPIRAL_BUILD_TESTS)
    juce_add_console_app(PassthroughTest PRODUCT_NAME "PassthroughTest")
    target_sources(PassthroughTest PRIVATE Tests/PassthroughTest.cpp ${SPIRAL_SOURCES})
    target_include_directories(PassthroughTest PRIVATE Source)
    target_compile_definitions(PassthroughTest PRIVATE
        JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_STANDALONE_APPLICATION=1
        MODERNSPIRAL_TEST_BUILD=1)
    target_link_libraries(PassthroughTest PRIVATE
        juce::juce_audio_utils juce::juce_dsp juce::juce_opengl
        juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
    enable_testing()
    add_test(NAME passthrough COMMAND PassthroughTest)
endif()
