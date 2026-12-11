cmake_minimum_required(VERSION 3.22)

# Universal Mac build: Apple Silicon (M-series) + Intel in one plugin
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "")
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")

project(VoxEffects VERSION 1.5.0)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.4
    GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)

juce_add_plugin(VoxEffects
    COMPANY_NAME "WOLLER"
    BUNDLE_ID "com.woller.voxeffects"
    PLUGIN_MANUFACTURER_CODE Wolr
    PLUGIN_CODE Vox1
    FORMATS VST3
    PRODUCT_NAME "VOX Effects"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Fx Tools)

juce_generate_juce_header(VoxEffects)

target_sources(VoxEffects PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/VoxEngine.cpp)

target_compile_definitions(VoxEffects PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    VOX_VERSION="${PROJECT_VERSION}")

target_link_libraries(VoxEffects
    PRIVATE juce::juce_audio_utils juce::juce_audio_formats
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)

# Optional test tool (not needed for the Mac build): -DVOX_BUILD_TESTS=ON
option(VOX_BUILD_TESTS "Build the VoxTest tool" OFF)
if(VOX_BUILD_TESTS)
    juce_add_console_app(VoxTest PRODUCT_NAME "VoxTest")
    juce_generate_juce_header(VoxTest)
    target_sources(VoxTest PRIVATE Tools/VoxTest.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp Source/VoxEngine.cpp)
    target_include_directories(VoxTest PRIVATE Source)
    target_compile_definitions(VoxTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JucePlugin_Name="VOX Effects" VOX_TEST_BUILD=1 JUCE_MODAL_LOOPS_PERMITTED=1 VOX_VERSION="${PROJECT_VERSION}")
    target_link_libraries(VoxTest PRIVATE juce::juce_audio_utils juce::juce_audio_formats juce::juce_recommended_config_flags)
endif()
