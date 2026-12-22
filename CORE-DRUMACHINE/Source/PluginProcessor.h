#pragma once
#include <JuceHeader.h>
#include <array>
#include <atomic>

class CoreDrumachineAudioProcessor final : public juce::AudioProcessor
{
public:
    CoreDrumachineAudioProcessor();
    ~CoreDrumachineAudioProcessor() override = default;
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
    double getTailLengthSeconds() const override { return 2.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return "Default Kit"; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;

    bool loadSample(int pad, const juce::File& file);
    juce::String getSampleName(int pad) const;
    std::array<float, 64> getWaveformPreview(int pad) const;
    juce::String getLibraryFolder() const;
    void setLibraryFolder(const juce::String& path);
    void triggerPad(int pad, float velocity = 1.0f);
    void setStep(int lane, int step, bool enabled);
    bool getStep(int lane, int step) const;
    void setStepProbability(int lane, int step, float probability);
    float getStepProbability(int lane, int step) const;
    void setStepVelocity(int lane, int step, float velocity);
    float getStepVelocity(int lane, int step) const;
    void setLaneLength(int lane, int length);
    int getLaneLength(int lane) const;
    void setMasterLevel(float level);
    void setPadModulation(int pad, float rateHz, float depth, int destination);
    void setPadModShape(int pad, int shape);
    int getPadModShape(int pad) const;
    void setPadPitch(int pad, float semitones);
    float getPadPitch(int pad) const;
    void setPadReverse(int pad, bool reversed);
    bool getPadReverse(int pad) const;
    void setPadSampleStart(int pad, float normalized);
    float getPadSampleStart(int pad) const;
    void setPadSampleEnd(int pad, float normalized);
    float getPadSampleEnd(int pad) const;
    float getPadModRate(int pad) const;
    float getPadModDepth(int pad) const;
    int getPadModDestination(int pad) const;
    float getMasterLevel() const { return masterLevel.load(); }
    static constexpr int padCount = 16;
    static constexpr int stepCount = 16;
    static constexpr int laneCount = 4;

private:
    struct PadVoice { juce::AudioBuffer<float> data; double position = 0.0; double increment = 1.0; double lfoPhase = 0.0; juce::uint64 lfoCycle = 0; float velocity = 1.0f; bool active = false; };
    juce::AudioFormatManager formatManager;
    std::array<PadVoice, padCount> voices;
    std::array<juce::String, padCount> sampleNames;
    std::array<double, padCount> sourceSampleRates {};
    std::array<std::array<std::atomic<float>, 64>, padCount> waveformPeaks;
    std::array<std::array<std::atomic<bool>, stepCount>, laneCount> steps;
    std::array<std::array<std::atomic<float>, stepCount>, laneCount> stepProbabilities;
    std::array<std::array<std::atomic<float>, stepCount>, laneCount> stepVelocities;
    std::array<std::atomic<int>, laneCount> laneLengths;
    std::atomic<float> masterLevel { 0.8f };
    std::array<std::atomic<float>, padCount> modRates, modDepths;
    std::array<std::atomic<int>, padCount> modDestinations, modShapes;
    std::array<std::atomic<float>, padCount> padPitch;
    std::array<std::atomic<bool>, padCount> padReverse;
    std::array<std::atomic<float>, padCount> padSampleStart, padSampleEnd;
    mutable juce::CriticalSection voiceLock;
    double currentSampleRate = 44100.0;
    juce::int64 lastSequencerStep = -1;
    juce::AudioProcessorValueTreeState parameters;
    juce::ValueTree extraState { "CORE_DRUMACHINE_STATE" };
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CoreDrumachineAudioProcessor)
};
