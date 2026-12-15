#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
    constexpr int scopeSize = 512;
    constexpr double twoPi = juce::MathConstants<double>::twoPi;
}

CoreSynthAudioProcessor::CoreSynthAudioProcessor()
    : AudioProcessor(BusesProperties()
          .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      parameters(*this, nullptr, "CORE_SYNTH_STATE", createParameterLayout())
{
    synth.addSound(new CoreSynthSound());

    for (int i = 0; i < 16; ++i)
        synth.addVoice(new CoreSynthVoice(parameters));

    for (auto& sample : scopeBuffer)
        sample.store(0.0f);
}

juce::AudioProcessorValueTreeState::ParameterLayout
CoreSynthAudioProcessor::createParameterLayout()
{
    using Float = juce::AudioParameterFloat;
    using Int = juce::AudioParameterInt;

    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    layout.add(std::make_unique<Float>("masterGain", "Master", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), 0.75f));
    layout.add(std::make_unique<Int>("oscCount", "OSC Count", 1, 8, 1));
    layout.add(std::make_unique<Float>("detune", "Detune", juce::NormalisableRange<float>(0.0f, 35.0f, 0.01f), 5.0f));
    layout.add(std::make_unique<Float>("attack", "Attack", juce::NormalisableRange<float>(0.001f, 5.0f, 0.001f, 0.35f), 0.01f));
    layout.add(std::make_unique<Float>("decay", "Decay", juce::NormalisableRange<float>(0.001f, 5.0f, 0.001f, 0.35f), 0.25f));
    layout.add(std::make_unique<Float>("sustain", "Sustain", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), 0.8f));
    layout.add(std::make_unique<Float>("release", "Release", juce::NormalisableRange<float>(0.01f, 8.0f, 0.001f, 0.35f), 0.45f));
    return layout;
}

CoreSynthAudioProcessor::CoreSynthVoice::CoreSynthVoice(juce::AudioProcessorValueTreeState& state)
    : apvts(state)
{
    oscillatorCount = apvts.getRawParameterValue("oscCount");
    detuneAmount = apvts.getRawParameterValue("detune");
}

bool CoreSynthAudioProcessor::CoreSynthVoice::canPlaySound(juce::SynthesiserSound* sound)
{
    return dynamic_cast<CoreSynthSound*>(sound) != nullptr;
}

void CoreSynthAudioProcessor::CoreSynthVoice::startNote(int midiNoteNumber, float velocity,
                                                         juce::SynthesiserSound*, int)
{
    baseFrequency = juce::MidiMessage::getMidiNoteInHertz(midiNoteNumber);
    noteVelocity = velocity;
    phases.fill(0.0);
    envelope.setSampleRate(getSampleRate());
    envelopeParameters.attack = apvts.getRawParameterValue("attack")->load();
    envelopeParameters.decay = apvts.getRawParameterValue("decay")->load();
    envelopeParameters.sustain = apvts.getRawParameterValue("sustain")->load();
    envelopeParameters.release = apvts.getRawParameterValue("release")->load();
    envelope.setParameters(envelopeParameters);
    envelope.noteOn();
}

void CoreSynthAudioProcessor::CoreSynthVoice::stopNote(float, bool allowTailOff)
{
    if (allowTailOff)
        envelope.noteOff();
    else
    {
        envelope.reset();
        clearCurrentNote();
    }
}

void CoreSynthAudioProcessor::CoreSynthVoice::renderNextBlock(juce::AudioBuffer<float>& output,
                                                               int startSample, int numSamples)
{
    if (!isVoiceActive())
        return;

    envelopeParameters.attack = apvts.getRawParameterValue("attack")->load();
    envelopeParameters.decay = apvts.getRawParameterValue("decay")->load();
    envelopeParameters.sustain = apvts.getRawParameterValue("sustain")->load();
    envelopeParameters.release = apvts.getRawParameterValue("release")->load();
    envelope.setParameters(envelopeParameters);

    const int count = juce::jlimit(1, 8, static_cast<int>(std::round(oscillatorCount->load())));
    const double detuneCents = static_cast<double>(detuneAmount->load());
    const double sr = getSampleRate();
    const int channels = output.getNumChannels();

    for (int sample = 0; sample < numSamples; ++sample)
    {
        float mixed = 0.0f;

        for (int osc = 0; osc < count; ++osc)
        {
            const double centered = count == 1 ? 0.0 : (static_cast<double>(osc) / (count - 1) - 0.5);
            const double cents = centered * detuneCents;
            const double frequency = baseFrequency * std::pow(2.0, cents / 1200.0);
            const double increment = twoPi * frequency / sr;

            mixed += static_cast<float>(std::sin(phases[static_cast<size_t>(osc)]));
            phases[static_cast<size_t>(osc)] += increment;
            if (phases[static_cast<size_t>(osc)] >= twoPi)
                phases[static_cast<size_t>(osc)] -= twoPi;
        }

        mixed /= static_cast<float>(count);
        const float value = mixed * envelope.getNextSample() * noteVelocity * 0.22f;

        for (int channel = 0; channel < channels; ++channel)
            output.addSample(channel, startSample + sample, value);
    }

    if (!envelope.isActive())
        clearCurrentNote();
}

void CoreSynthAudioProcessor::prepareToPlay(double sampleRate, int)
{
    synth.setCurrentPlaybackSampleRate(sampleRate);
    for (auto& sample : scopeBuffer)
        sample.store(0.0f);
    scopeWritePosition.store(0);
}

void CoreSynthAudioProcessor::releaseResources()
{
}

bool CoreSynthAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto output = layouts.getMainOutputChannelSet();
    return output == juce::AudioChannelSet::mono() || output == juce::AudioChannelSet::stereo();
}

void CoreSynthAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer,
                                           juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;
    buffer.clear();

    synth.renderNextBlock(buffer, midiMessages, 0, buffer.getNumSamples());

    const float master = parameters.getRawParameterValue("masterGain")->load();
    buffer.applyGain(master);

    const int channels = buffer.getNumChannels();
    const int samples = buffer.getNumSamples();
    int write = scopeWritePosition.load();

    for (int i = 0; i < samples; ++i)
    {
        float value = 0.0f;
        for (int ch = 0; ch < channels; ++ch)
            value += buffer.getSample(ch, i);

        value /= static_cast<float>(juce::jmax(1, channels));
        scopeBuffer[static_cast<size_t>(write)].store(value, std::memory_order_relaxed);
        write = (write + 1) % scopeSize;
    }

    scopeWritePosition.store(write, std::memory_order_relaxed);
}

float CoreSynthAudioProcessor::getScopeSample(int index) const noexcept
{
    const int read = (scopeWritePosition.load(std::memory_order_relaxed) + index) % scopeSize;
    return scopeBuffer[static_cast<size_t>(read)].load(std::memory_order_relaxed);
}

void CoreSynthAudioProcessor::savePreset(const juce::File& file)
{
    auto xml = parameters.copyState().createXml();
    if (xml != nullptr)
        xml->writeTo(file);
}

bool CoreSynthAudioProcessor::loadPreset(const juce::File& file)
{
    if (!file.existsAsFile())
        return false;

    std::unique_ptr<juce::XmlElement> xml(juce::XmlDocument::parse(file));
    if (xml == nullptr)
        return false;

    auto tree = juce::ValueTree::fromXml(*xml);
    if (!tree.isValid() || tree.getType() != parameters.state.getType())
        return false;

    parameters.replaceState(tree);
    return true;
}

void CoreSynthAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = parameters.copyState();
    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    if (xml != nullptr)
        copyXmlToBinary(*xml, destData);
}

void CoreSynthAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xml(getXmlFromBinary(data, sizeInBytes));
    if (xml != nullptr && xml->hasTagName(parameters.state.getType().toString()))
    {
        auto tree = juce::ValueTree::fromXml(*xml);
        if (tree.isValid())
            parameters.replaceState(tree);
    }
}

juce::AudioProcessorEditor* CoreSynthAudioProcessor::createEditor()
{
    return new CoreSynthAudioProcessorEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new CoreSynthAudioProcessor();
}
