#pragma once

#include <JuceHeader.h>
#include <array>
#include <atomic>

class CoreSynthAudioProcessor final : public juce::AudioProcessor
{
public:
    CoreSynthAudioProcessor();
    ~CoreSynthAudioProcessor() override = default;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 8.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return "Default"; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState parameters;

    void savePreset(const juce::File& file);
    bool loadPreset(const juce::File& file);
    float getScopeSample(int index) const noexcept;

private:
    class CoreSynthVoice final : public juce::SynthesiserVoice
    {
    public:
        explicit CoreSynthVoice(juce::AudioProcessorValueTreeState& state);
        bool canPlaySound(juce::SynthesiserSound* sound) override;
        void startNote(int midiNoteNumber, float velocity,
                       juce::SynthesiserSound*, int) override;
        void stopNote(float velocity, bool allowTailOff) override;
        void pitchWheelMoved(int) override {}
        void controllerMoved(int, int) override {}
        void renderNextBlock(juce::AudioBuffer<float>&, int startSample,
                             int numSamples) override;

    private:
        juce::AudioProcessorValueTreeState& apvts;
        juce::ADSR envelope;
        juce::ADSR::Parameters envelopeParameters;
        std::array<double, 8> phases {};
        double baseFrequency = 440.0;
        float noteVelocity = 0.0f;
        std::atomic<float>* oscillatorCount = nullptr;
        std::atomic<float>* detuneAmount = nullptr;
        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CoreSynthVoice)
    };

    class CoreSynthSound final : public juce::SynthesiserSound
    {
    public:
        bool appliesToNote(int) override { return true; }
        bool appliesToChannel(int) override { return true; }
    };

    juce::Synthesiser synth;
    std::array<std::atomic<float>, 512> scopeBuffer {};
    std::atomic<int> scopeWritePosition { 0 };

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CoreSynthAudioProcessor)
};
