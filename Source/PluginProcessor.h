#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>
#include "Engines/EngineCatalog.h"
#include "Engines/Spectral/SpectralCore.h"
#include "Engines/Wavetable/WavetableCore.h"
#include "Engines/Sample/SampleCore.h"
#include "Engines/Granular/GranularCore.h"
#include "Engines/FM/FMOperator.h"
#include "Engines/PhaseDistortion/PhaseDistortion.h"
#include "Engines/Hybrid/LayerMixer.h"
#include "Modulation/ModulationRoutes.h"
#include "Modulation/ModulationSources.h"
#include "Modulation/HaloSequencer.h"
#include "Effects/Rack/EffectsRackIntegration.h"
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

// Slots 0-2 belong to oscillators 1-3; slot 3 is the dedicated SAMPLER layer.
inline constexpr std::size_t sampleSlotCount = 4;
inline constexpr int samplerSlot = 3;

class SynthVoice : public juce::SynthesiserVoice
{
public:
    explicit SynthVoice(const core::wavetable::Bank& bank);
    bool prepareToPlay(double sampleRate);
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
    float getModEnvelopeForModulation(int index) const
    {
        return modEnvelopes[static_cast<std::size_t>(index)].getValue();
    }
    float getHaloValue() const { return halo.getValue(); }
    int getHaloStage() const { return halo.getStage(); }

    juce::AudioProcessorValueTreeState* parameters = nullptr;
    const coresynth::modulation::MacroSnapshot* macros = nullptr;
    const std::array<const core::sample::SampleData*, sampleSlotCount>* sampleBlock = nullptr;
    const std::array<std::uint64_t, sampleSlotCount>* sampleBlockGenerations = nullptr;
    const double* hostBpm = nullptr;

private:
    struct OscillatorSettings
    {
        float level, detune, pan, pulseWidth;
        int type;
        core::engine::Kind engine = core::engine::Kind::analog;
        bool wavetable;
        float position;
        int unison;
        float unisonDetune, unisonSpread;
        float fmRatio, fmIndex, fmFeedback, pdShape;
    };

    struct ModulationRoute
    {
        int source, destination, auxiliaryDestination, sampleDestination, macroSource;
        float depth, macroValue;
    };

    enum class EnvelopeStage { idle, attack, decay, sustain, release };
    static constexpr int maxUnison = 8;
    float oscPhase[4][maxUnison] {};
    std::array<std::array<core::fm::Operator, maxUnison>, 4> fmOperators;
    const core::wavetable::Bank& wavetableBank;
    std::array<juce::SmoothedValue<float>, 3> wavetablePositions;
    std::array<core::sample::Player, 3> samplePlayers;
    std::array<core::granular::Player, 3> granularPlayers;
    std::array<std::array<juce::SmoothedValue<float>, 4>, 3> granularControls;
    std::array<std::uint64_t, 3> granularSampleGenerations {};
    std::array<bool, 3> granularNoteStarted {}, previousGranularEnabled {};
    bool noteGate = false;
    float subPhase = 0.0f;

    core::sample::Player samplerPlayer;
    coresynth::hybrid::LayerMixer layerMixer;
    std::array<coresynth::modulation::Lfo, coresynth::modulation::lfoCount> lfos;
    std::array<coresynth::modulation::ModEnvelope, coresynth::modulation::modEnvelopeCount> modEnvelopes;
    coresynth::modulation::HaloSequencer halo;
    coresynth::modulation::HaloSequencer::Settings readHaloSettings() const;
    std::uint32_t lfoSeed = 0x1234567u;
    float envelope = 0.0f;
    float haloRatchetEnvelope = 0.0f;
    float noteVelocity = 0.0f;
    float releaseLevel = 0.0f;
    float currentFrequency = 0.0f;
    double sampleRate = 44100.0;
    float pitchWheelSemitones = 0.0f;
    EnvelopeStage envelopeStage = EnvelopeStage::idle;
    juce::dsp::StateVariableTPTFilter<float> filter1;
    juce::dsp::StateVariableTPTFilter<float> filter2;

    float oscValue(int index, int unisonVoice, float frequency, const OscillatorSettings& settings);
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
    ~CORESynthAudioProcessor() override;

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
    double getTailLengthSeconds() const override { return 10.0 + effectsRack.tailSeconds(); }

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
    // Stage (0-15, or -1 when no voice sounds) and CV of the loudest voice's HALO-16.
    int getHaloDisplayStage() const noexcept { return haloDisplayStage.load(std::memory_order_relaxed); }
    float getHaloDisplayValue() const noexcept { return haloDisplayValue.load(std::memory_order_relaxed); }
    double getHostBpm() const noexcept { return publishedBpm.load(std::memory_order_relaxed); }
    bool hasRackPreparationError() const noexcept { return effectsRack.hasPreparationError(); }
    bool hasGranularPreparationError() const noexcept { return granularPreparationError.load(); }
    juce::Result loadSample(int oscillatorIndex, const juce::File& file);
    std::shared_ptr<const core::sample::SampleData> getSampleForDisplay(int oscillatorIndex) const;
    juce::String getSampleError(int oscillatorIndex) const;
    juce::String getStateError() const;
    bool isStateRestorePending() const noexcept
    {
        const auto snapshot = latestState.load();
        return (snapshot >> 2) > processedStateSequence.load() || snapshot != latestState.load();
    }

private:
#if defined(CORE_SYNTH_TESTING)
    friend struct CORESynthStateRestoreTestAccess;
#endif
    struct SampleAsset
    {
        std::shared_ptr<const core::sample::SampleData> sample;
        juce::String name, error, encoded;
        std::uint64_t generation = 0;
    };
    struct StateSlot
    {
        std::unique_ptr<char[]> bytes;
        // 0 = unused, 1 = producer owns it, 2 = published.
        std::atomic<int> state { 0 };
        std::atomic<int> readers { 0 };
        std::size_t size = 0;
        std::uint64_t sequence = 0;
        std::array<std::uint64_t, sampleSlotCount> sampleVersions {};
    };
    static constexpr std::size_t maxSampleBytes = 3 * 1024 * 1024;
    static constexpr std::size_t maxStateBytes = 16 * 1024 * 1024;
    std::array<StateSlot, 3> stateSlots;
    std::atomic<std::uint64_t> latestState { 0 };
    std::atomic<std::uint64_t> nextStateSequence { 0 }, processedStateSequence { 0 };
    std::atomic<bool> stateQueueError { false }, stateDecodeError { false }, stopSampleWorker { false };
    std::thread sampleWorker;
    mutable std::recursive_mutex stateRestoreMutex;
    mutable std::mutex sampleMutex;
    std::array<std::unique_ptr<SampleAsset>, sampleSlotCount> sampleAssets;
    // At most one retired asset per slot can be pinned by the single audio callback.
    std::array<std::unique_ptr<SampleAsset>, sampleSlotCount> retiredSamples;
    std::array<std::atomic<const SampleAsset*>, sampleSlotCount> publishedSamples {}, sampleHazards {};
    std::array<std::atomic<std::uint64_t>, sampleSlotCount> sampleVersions {};
    std::atomic<std::uint64_t> nextSampleGeneration { 1 };
    std::array<std::atomic<bool>, sampleSlotCount> sampleRestorePending {};
    std::atomic<bool> granularPreparationError { true };
    std::array<const core::sample::SampleData*, sampleSlotCount> sampleBlock {};
    std::array<std::uint64_t, sampleSlotCount> sampleBlockGenerations {};

    void sampleWorkerLoop();
    bool restoreSamples(const void* data, int size, std::uint64_t sequence,
                        const std::array<std::uint64_t, sampleSlotCount>& versions);
    void publishSample(std::size_t index, std::unique_ptr<SampleAsset> asset);
    void collectRetiredSamples();
    int acquireLatestState();
    void releaseState(int slot);

    const std::unique_ptr<const core::wavetable::Bank> wavetableBank;
    juce::AudioProcessorValueTreeState apvts;
    coresynth::effects::EffectsRackIntegration effectsRack;
    std::unique_ptr<core::spectral::StreamingProcessor> spectralProcessor;
    coresynth::modulation::MacroSnapshot macroSnapshot;
    std::array<std::atomic<float>*, coresynth::modulation::macroCount> macroParameters {};
    std::array<std::atomic<float>*, coresynth::modulation::routeCount> macroSourceParameters {};
    juce::Synthesiser synthesiser;
    juce::SmoothedValue<float> masterGain;
    juce::dsp::Reverb reverb;
    std::vector<float> delayBuffer[2];
    std::size_t delayWriteIndex = 0;
    double currentSampleRate = 44100.0;
    std::array<coresynth::modulation::Lfo, coresynth::modulation::lfoCount> globalLfos;
    double hostBpm = 120.0;
    std::atomic<double> publishedBpm { 120.0 };
    std::atomic<float> outputPeakLeft { 0.0f };
    std::atomic<float> outputPeakRight { 0.0f };
    std::atomic<int> haloDisplayStage { -1 };
    std::atomic<float> haloDisplayValue { 0.0f };

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameters();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CORESynthAudioProcessor)
};
