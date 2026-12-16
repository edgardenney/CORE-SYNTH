cmake_minimum_required(VERSION 3.22)

project(CORE_SYNTH VERSION 0.1.0)

if(DEFINED JUCE_SOURCE_DIR)
    add_subdirectory("${JUCE_SOURCE_DIR}" JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.8
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

if(WIN32)
    set(CORE_SYNTH_COPY_PLUGIN FALSE)
else()
    set(CORE_SYNTH_COPY_PLUGIN TRUE)
endif()

juce_add_plugin(CORESynth
    COMPANY_NAME "edgardenney"
    BUNDLE_ID "com.edgardenney.coresynth"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD ${CORE_SYNTH_COPY_PLUGIN}
    PLUGIN_MANUFACTURER_CODE EdGa
    PLUGIN_CODE Crs1
    LV2URI "https://edgardenney.com/plugins/coresynth"
    FORMATS VST3 AU LV2 Standalone
    PRODUCT_NAME "CORE_SYNTH")

target_sources(CORESynth PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginProcessor.h
    Source/Engines/Analog/AnalogOscillator.cpp
    Source/Engines/Analog/AnalogOscillator.h
    Source/Engines/Wavetable/WavetableCore.cpp
    Source/Engines/Wavetable/WavetableCore.h
    Source/Engines/Sample/SampleCore.cpp
    Source/Engines/Sample/SampleCore.h
    Source/Engines/Granular/GranularCore.cpp
    Source/Engines/Granular/GranularCore.h
    Source/Engines/FM/FMOperator.cpp
    Source/Engines/PhaseDistortion/PhaseDistortion.cpp
    Source/Engines/Spectral/SpectralCore.cpp
    Source/Engines/Spectral/SpectralCore.h
    Source/Effects/Rack/EffectsRackCore.h
    Source/Effects/Rack/EffectsRackIntegration.h
    Source/FactoryPresets.cpp
    Source/FactoryPresets.h
    Source/PluginEditor.cpp
    Source/PluginEditor.h)

target_compile_definitions(CORESynth
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(CORESynth
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

option(CORE_SYNTH_BUILD_TESTS "Build CORE//SYNTH tests" OFF)
if(CORE_SYNTH_BUILD_TESTS)
    enable_testing()
    target_compile_definitions(CORESynth PUBLIC CORE_SYNTH_TESTING=1)
    juce_add_console_app(CORESynthTests PRODUCT_NAME "CORE_SYNTH_Tests")
    target_sources(CORESynthTests PRIVATE Tests/SynthTests.cpp)
    target_link_libraries(CORESynthTests PRIVATE CORESynth juce::juce_audio_utils juce::juce_dsp)
    juce_add_console_app(CORESynthEditorScreenshot PRODUCT_NAME "CORE_SYNTH_EditorScreenshot")
    target_sources(CORESynthEditorScreenshot PRIVATE Tests/EditorScreenshot.cpp)
    target_link_libraries(CORESynthEditorScreenshot PRIVATE CORESynth juce::juce_audio_utils juce::juce_dsp)
    add_executable(CORESynthWavetableTests
        Source/Engines/Wavetable/WavetableCore.cpp
        Tests/WavetableCoreTests.cpp)
    target_compile_features(CORESynthWavetableTests PRIVATE cxx_std_17)
    add_executable(CORESynthEffectsRackTests Tests/EffectsRackCoreTests.cpp)
    target_compile_features(CORESynthEffectsRackTests PRIVATE cxx_std_17)
    add_executable(CORESynthFilterEffectsTests Tests/FilterEffectsTests.cpp)
    target_compile_features(CORESynthFilterEffectsTests PRIVATE cxx_std_17)
    add_executable(CORESynthDynamicsEffectsTests Tests/DynamicsEffectsTests.cpp)
    target_compile_features(CORESynthDynamicsEffectsTests PRIVATE cxx_std_17)
    add_executable(CORESynthModulationEffectsTests Tests/ModulationEffectsTests.cpp)
    target_compile_features(CORESynthModulationEffectsTests PRIVATE cxx_std_17)
    add_executable(CORESynthDistortionEffectsTests Tests/DistortionEffectsTests.cpp)
    target_compile_features(CORESynthDistortionEffectsTests PRIVATE cxx_std_17)
    add_executable(CORESynthUtilityEffectsTests Tests/UtilityEffectsTests.cpp)
    target_compile_features(CORESynthUtilityEffectsTests PRIVATE cxx_std_17)
    add_executable(CORESynthSampleTests
        Source/Engines/Sample/SampleCore.cpp
        Tests/SampleCoreTests.cpp)
    target_compile_features(CORESynthSampleTests PRIVATE cxx_std_17)
    add_executable(CORESynthGranularTests
        Source/Engines/Sample/SampleCore.cpp
        Source/Engines/Granular/GranularCore.cpp
        Tests/GranularCoreTests.cpp)
    target_compile_features(CORESynthGranularTests PRIVATE cxx_std_17)
    add_executable(CORESynthMsegTests Tests/MsegTests.cpp)
    target_compile_features(CORESynthMsegTests PRIVATE cxx_std_17)
    add_executable(CORESynthMsegBankTests Tests/MsegBankTests.cpp)
    target_compile_features(CORESynthMsegBankTests PRIVATE cxx_std_17)
    add_executable(CORESynthEngineCatalogTests Tests/EngineCatalogTests.cpp)
    target_compile_features(CORESynthEngineCatalogTests PRIVATE cxx_std_17)
    add_executable(CORESynthHybridLayerMixerTests Tests/HybridLayerMixerTests.cpp)
    target_compile_features(CORESynthHybridLayerMixerTests PRIVATE cxx_std_17)
    add_executable(CORESynthFMOperatorTests Source/Engines/FM/FMOperator.cpp Tests/FMOperatorTests.cpp)
    target_compile_features(CORESynthFMOperatorTests PRIVATE cxx_std_17)
    add_executable(CORESynthWavefolderTests Tests/WavefolderEffectsTests.cpp)
    target_compile_features(CORESynthWavefolderTests PRIVATE cxx_std_17)
    add_executable(CORESynthPhaseDistortionTests Source/Engines/PhaseDistortion/PhaseDistortion.cpp Tests/PhaseDistortionTests.cpp)
    target_compile_features(CORESynthPhaseDistortionTests PRIVATE cxx_std_17)
    add_executable(CORESynthSpectralTests Source/Engines/Spectral/SpectralCore.cpp Tests/SpectralCoreTests.cpp)
    target_compile_features(CORESynthSpectralTests PRIVATE cxx_std_17)
    add_dependencies(CORESynthTests CORESynthWavetableTests CORESynthEffectsRackTests CORESynthSampleTests
        CORESynthFilterEffectsTests CORESynthDynamicsEffectsTests CORESynthModulationEffectsTests
        CORESynthDistortionEffectsTests CORESynthUtilityEffectsTests CORESynthGranularTests
        CORESynthMsegTests CORESynthMsegBankTests CORESynthEngineCatalogTests CORESynthHybridLayerMixerTests CORESynthFMOperatorTests CORESynthWavefolderTests CORESynthPhaseDistortionTests CORESynthSpectralTests)
    add_test(NAME CORESynthTests COMMAND CORESynthTests)
    add_test(NAME CORESynthWavetableTests COMMAND CORESynthWavetableTests)
    add_test(NAME CORESynthEffectsRackTests COMMAND CORESynthEffectsRackTests)
    add_test(NAME CORESynthFilterEffectsTests COMMAND CORESynthFilterEffectsTests)
    add_test(NAME CORESynthDynamicsEffectsTests COMMAND CORESynthDynamicsEffectsTests)
    add_test(NAME CORESynthModulationEffectsTests COMMAND CORESynthModulationEffectsTests)
    add_test(NAME CORESynthDistortionEffectsTests COMMAND CORESynthDistortionEffectsTests)
    add_test(NAME CORESynthUtilityEffectsTests COMMAND CORESynthUtilityEffectsTests)
    add_test(NAME CORESynthSampleTests COMMAND CORESynthSampleTests)
    add_test(NAME CORESynthGranularTests COMMAND CORESynthGranularTests)
    add_test(NAME CORESynthMsegTests COMMAND CORESynthMsegTests)
    add_test(NAME CORESynthMsegBankTests COMMAND CORESynthMsegBankTests)
    add_test(NAME CORESynthEngineCatalogTests COMMAND CORESynthEngineCatalogTests)
    add_test(NAME CORESynthHybridLayerMixerTests COMMAND CORESynthHybridLayerMixerTests)
    add_test(NAME CORESynthFMOperatorTests COMMAND CORESynthFMOperatorTests)
    add_test(NAME CORESynthWavefolderTests COMMAND CORESynthWavefolderTests)
    add_test(NAME CORESynthPhaseDistortionTests COMMAND CORESynthPhaseDistortionTests)
    add_test(NAME CORESynthSpectralTests COMMAND CORESynthSpectralTests)
endif()
