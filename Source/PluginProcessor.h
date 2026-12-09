#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>
#include "Engines/Wavetable/WavetableCore.h"
#include "Modulation/ModulationRoutes.h"
#include <atomic>
#include <cstdint>
#include <vector>

class SynthVoice : public juce::SynthesiserVoice
{
public:
    explicit SynthVoice(const core::wavetable::Bank& bank);
    void prepareToPlay(double sampleRate);
    bool canPlaySound(juce::SynthesiserSound* sound) override;
    void startNote(int midiNoteNumber, float velocity,
                   juce::SynthesiserSound* sound,
                   int currentPitchWheelPosition) override;
    void stopNote(float velocity, bool allowTailOff) override;
    void pitchWheelMoved(int newPitchWheelValue) override;
    void controllerMoved(int, int) override {}
    using juce::SynthesiserVoice::renderNextBlock;
    void renderNextBlock(juce::AudioBuffer<float>& outputBuffer,
                         int startSample, int numSamples) override;
    float getEnvelopeForModulation() const { return envelope; }
    float getVelocityForModulation() const { return noteVelocity; }

    juce::AudioProcessorValueTreeState* parameters = nullptr;
    const coresynth::modulation::MacroSnapshot* macros = nullptr;

private:
    struct OscillatorSettings
    {
        float level, detune, pan, pulseWidth;
        int type, engine;
        bool wavetable;
        float position;
    };

    struct ModulationRoute
    {
        int source, destination, auxiliaryDestination, macroSource;
        float depth, macroValue;
    };

    enum class EnvelopeStage { idle, attack, decay, sustain, release };
    float oscPhase[4] {};
    const core::wavetable::Bank& wavetableBank;
    std::array<juce::SmoothedValue<float>, 3> wavetablePositions;
    float subPhase = 0.0f;
    std::uint32_t noiseState = 0xA341316Cu;
    float lfoPhase = 0.0f;
    float envelope = 0.0f;
    float noteVelocity = 0.0f;
    float releaseLevel = 0.0f;
    float currentFrequency = 0.0f;
    double sampleRate = 44100.0;
    float pitchWheelSemitones = 0.0f;
    EnvelopeStage envelopeStage = EnvelopeStage::idle;
    juce::dsp::StateVariableTPTFilter<float> filter1;
    juce::dsp::StateVariableTPTFilter<float> filter2;

    float oscValue(int index, float baseFrequency, const OscillatorSettings& settings);
};

class SynthSound : public juce::SynthesiserSound
{
public:
    bool appliesToNote(int) override { return true; }
    bool appliesToChannel(int) override { return true; }
};

class CORESynthAudioProcessor : public juce::AudioProcessor
{
public:
    CORESynthAudioProcessor();
    ~CORESynthAudioProcessor() override = default;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    using juce::AudioProcessor::processBlock;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "CORE//SYNTH"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 10.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return "Init"; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;

    juce::AudioProcessorValueTreeState& getAPVTS() { return apvts; }
    const core::wavetable::Bank& getWavetableBank() const { return *wavetableBank; }
    void loadFactoryPreset(int index);
    float consumeOutputPeak(int channel);

private:
    const std::unique_ptr<const core::wavetable::Bank> wavetableBank;
    juce::AudioProcessorValueTreeState apvts;
    coresynth::modulation::MacroSnapshot macroSnapshot;
    std::array<std::atomic<float>*, coresynth::modulation::macroCount> macroParameters {};
    std::array<std::atomic<float>*, coresynth::modulation::routeCount> macroSourceParameters {};
    juce::Synthesiser synthesiser;
    juce::SmoothedValue<float> masterGain;
    juce::dsp::Reverb reverb;
    std::vector<float> delayBuffer[2];
    std::size_t delayWriteIndex = 0;
    double currentSampleRate = 44100.0;
    float globalLfoPhase = 0.0f;
    std::atomic<float> outputPeakLeft { 0.0f };
    std::atomic<float> outputPeakRight { 0.0f };

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameters();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CORESynthAudioProcessor)
};
