cmake_minimum_required(VERSION 3.22)

project(CORE_SYNTH VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(FetchContent)
FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.10
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(JUCE)

juce_add_plugin(CORE_SYNTH
    COMPANY_NAME "Edgars Dzenis"
    BUNDLE_ID com.edgarsdzenis.coresynth
    PLUGIN_MANUFACTURER_CODE EdDz
    PLUGIN_CODE CrSy
    FORMATS VST3
    PRODUCT_NAME "CORE SYNTH"
    DESCRIPTION "CORE//SYNTH Hybrid Digital-Analog Synthesizer"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
)

juce_generate_juce_header(CORE_SYNTH)

# The current repository stores the four plugin source files in its root.
# Keep these paths in sync with the actual checked-in layout.
target_sources(CORE_SYNTH
    PRIVATE
        PluginProcessor.cpp
        PluginProcessor.h
        PluginEditor.cpp
        PluginEditor.h
)

target_compile_definitions(CORE_SYNTH
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
)

target_link_libraries(CORE_SYNTH
    PRIVATE
        juce::juce_audio_utils
        juce::juce_audio_processors
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)

if(MSVC)
    target_compile_options(CORE_SYNTH PRIVATE /W4 /permissive-)
endif()
