#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include "../Source/FactoryPresets.h"

#include <cmath>
#include <chrono>
#include <cstring>
#include <iostream>
#include <limits>
#include <numeric>
#include <set>
#include <stdexcept>

#if defined(CORE_SYNTH_TESTING)
struct CORESynthEditorTestAccess
{
    static void refreshRackStatus(CORESynthAudioProcessorEditor& editor)
    {
        editor.timerCallback();
    }
};

struct CORESynthStateRestoreTestAccess
{
    static void prepareRack(CORESynthAudioProcessor& synth, double rate)
    {
        synth.effectsRack.prepare(rate);
    }

    static std::unique_lock<std::recursive_mutex> blockSamplePublication(CORESynthAudioProcessor& synth)
    {
        return std::unique_lock<std::recursive_mutex>(synth.stateRestoreMutex);
    }
    static bool workerHasQueuedState(CORESynthAudioProcessor& synth)
    {
        const auto latest = synth.latestState.load();
        return latest != 0 && synth.stateSlots[static_cast<std::size_t>((latest & 3u) - 1u)].readers.load() > 0;
    }
    static std::array<const char*, 3> stateSlotBuffers(CORESynthAudioProcessor& synth)
    {
        std::array<const char*, 3> buffers {};
        for (std::size_t i = 0; i < buffers.size(); ++i)
            buffers[i] = synth.stateSlots[i].bytes.get();
        return buffers;
    }
    static std::array<int, 3> blockAvailableSlots(CORESynthAudioProcessor& synth)
    {
        std::array<int, 3> previous {};
        const auto latest = synth.latestState.load();
        for (std::size_t i = 0; i < previous.size(); ++i)
            previous[i] = latest != 0 && i == static_cast<std::size_t>((latest & 3u) - 1u)
                        ? -1 : synth.stateSlots[i].state.exchange(1);
        return previous;
    }
    static void unblockSlots(CORESynthAudioProcessor& synth, const std::array<int, 3>& previous)
    {
        for (std::size_t i = 0; i < previous.size(); ++i)
            if (previous[i] >= 0)
                synth.stateSlots[i].state.store(previous[i]);
    }
};
#endif

namespace
{
void require(bool condition, const char* message)
{
    if (!condition)
        throw std::runtime_error(message);
}

void set(CORESynthAudioProcessor& synth, const char* id, float value)
{
    auto* parameter = synth.getAPVTS().getParameter(id);
    require(parameter != nullptr, "Parameter not found");
    parameter->setValueNotifyingHost(parameter->convertTo0to1(value));
}

void restore(CORESynthAudioProcessor& synth, const juce::MemoryBlock& data)
{
    synth.setStateInformation(data.getData(), static_cast<int>(data.getSize()));
    for (int i = 0; i < 500 && synth.isStateRestorePending(); ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    require(!synth.isStateRestorePending(), "State restore timed out");
}

void init(CORESynthAudioProcessor& synth, double rate)
{
    synth.prepareToPlay(rate, 256);
    for (int i = 1; i <= 4; ++i)
    {
        const auto prefix = "osc" + juce::String(i);
        set(synth, (prefix + "_level").toRawUTF8(), i == 1 ? 1.0f : 0.0f);
    }
    set(synth, "osc1_engine", 0.0f);
    set(synth, "osc1_type", 0.0f);
    set(synth, "filter1_type", 3.0f);
    set(synth, "filter2_type", 3.0f);
    set(synth, "attack", 0.01f);
    set(synth, "decay", 0.03f);
    set(synth, "sustain", 0.25f);
    set(synth, "release", 0.1f);
    set(synth, "mx_lfo_cutoff", 0.0f);
    set(synth, "mx_env_cutoff", 0.0f);
    set(synth, "mx_vel_cutoff", 0.0f);
    set(synth, "mx_vel_level", 0.0f);
    set(synth, "master", 1.0f);
    set(synth, "sub_level", 0.0f);
    set(synth, "sub_wave", 0.0f);
    set(synth, "sub_octave", 0.0f);
    set(synth, "noise_level", 0.0f);
}

float rms(const juce::AudioBuffer<float>& buffer, int start, int end)
{
    double sum = 0.0;
    for (int i = start; i < end; ++i)
    {
        const auto value = buffer.getSample(0, i);
        require(std::isfinite(value), "Non-finite audio output");
        sum += value * value;
    }
    return static_cast<float>(std::sqrt(sum / (end - start)));
}

float channelRms(const juce::AudioBuffer<float>& buffer, int channel, int start, int end)
{
    double sum = 0.0;
    for (int i = start; i < end; ++i)
    {
        const auto value = buffer.getSample(channel, i);
        require(std::isfinite(value), "Non-finite audio output");
        sum += value * value;
    }
    return static_cast<float>(std::sqrt(sum / (end - start)));
}

juce::AudioBuffer<float> render(CORESynthAudioProcessor& synth, int samples,
                                int note, float velocity, int noteOff = -1)
{
    const auto latency = juce::jmax(0, synth.getLatencySamples());
    juce::AudioBuffer<float> rendered(2, samples + latency);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, note, velocity), 0);
    if (noteOff >= 0)
        midi.addEvent(juce::MidiMessage::noteOff(1, note), noteOff);
    synth.processBlock(rendered, midi);

    // Keep musical test timelines latency-neutral while still exercising the
    // real plugin delay reported to the host.
    juce::AudioBuffer<float> buffer(2, samples);
    for (int channel = 0; channel < 2; ++channel)
        buffer.copyFrom(channel, 0, rendered, channel, latency, samples);
    return buffer;
}

struct TemporaryWav
{
    juce::File file = juce::File::getCurrentWorkingDirectory().getChildFile(
        "coresynth-sampler-test-" + juce::Uuid().toString() + ".wav");
    ~TemporaryWav() { file.deleteFile(); }
};

void loadSamplerFixture(CORESynthAudioProcessor& synth, const TemporaryWav& wavFile)
{
    if (!wavFile.file.existsAsFile())
    {
        juce::MemoryOutputStream wav;
        constexpr int frames = 4800;
        wav.write("RIFF", 4);
        wav.writeInt(36 + frames * 2);
        wav.write("WAVEfmt ", 8);
        wav.writeInt(16);
        wav.writeShort(1);
        wav.writeShort(1);
        wav.writeInt(48000);
        wav.writeInt(48000 * 2);
        wav.writeShort(2);
        wav.writeShort(16);
        wav.write("data", 4);
        wav.writeInt(frames * 2);
        for (int i = 0; i < frames; ++i)
            wav.writeShort(static_cast<short>(8000.0 * std::sin(juce::MathConstants<double>::twoPi * 200.0 * i / 48000.0)));
        require(wavFile.file.replaceWithData(wav.getData(), wav.getDataSize()), "Create sampler WAV fixture");
    }
    require(synth.loadSample(samplerSlot, wavFile.file).wasOk(), "Sampler slot must load a WAV");
    set(synth, "sampler_loop", 1.0f);
}

void testExtendedOscillatorEngineIntegration()
{
    CORESynthAudioProcessor analog, fm, phaseDistortion;
    for (auto* synth : { &analog, &fm, &phaseDistortion })
    {
        init(*synth, 48000.0);
        set(*synth, "sustain", 1.0f);
        set(*synth, "attack", 0.001f);
        set(*synth, "decay", 0.001f);
    }

    set(fm, "osc1_engine_ext", 1.0f);
    set(fm, "osc1_fm_ratio", 2.0f);
    set(fm, "osc1_fm_index", 5.0f);
    set(fm, "osc1_fm_feedback", 0.15f);

    set(phaseDistortion, "osc1_engine_ext", 2.0f);
    set(phaseDistortion, "osc1_pd_shape", 0.2f);

    const auto reference = render(analog, 12000, 60, 1.0f);
    const auto fmAudio = render(fm, 12000, 60, 1.0f);
    const auto pdAudio = render(phaseDistortion, 12000, 60, 1.0f);

    require(rms(fmAudio, 3000, 12000) > 0.01f,
            "FM engine selection must produce audible plugin output");
    require(rms(pdAudio, 3000, 12000) > 0.01f,
            "Phase distortion engine selection must produce audible plugin output");

    double fmDifference = 0.0;
    double pdDifference = 0.0;
    for (int i = 3000; i < 12000; ++i)
    {
        fmDifference += std::abs(reference.getSample(0, i) - fmAudio.getSample(0, i));
        pdDifference += std::abs(reference.getSample(0, i) - pdAudio.getSample(0, i));
    }
    require(fmDifference > 5.0,
            "FM parameters must change the rendered plugin signal");
    require(pdDifference > 5.0,
            "Phase distortion shape must change the rendered plugin signal");
}

void testSpectralPluginIntegration()
{
    CORESynthAudioProcessor dry, shifted;
    init(dry, 48000.0);
    init(shifted, 48000.0);
    for (auto* synth : { &dry, &shifted })
    {
        set(*synth, "sustain", 1.0f);
        set(*synth, "attack", 0.001f);
        set(*synth, "decay", 0.001f);
        require(synth->getLatencySamples() == static_cast<int>(core::spectral::StreamingProcessor::latencySamples),
                "Spectral STFT latency must be reported to the host");
    }
    require(dry.getAPVTS().getRawParameterValue("spectral_mix") != nullptr
            && dry.getAPVTS().getRawParameterValue("spectral_freeze") != nullptr,
            "Spectral controls must be registered as host parameters");

    CORESynthAudioProcessor latencyCheck;
    init(latencyCheck, 48000.0);
    juce::AudioBuffer<float> latencyBuffer(2, 2048);
    juce::MidiBuffer latencyMidi;
    latencyMidi.addEvent(juce::MidiMessage::noteOn(1, 57, 1.0f), 0);
    latencyCheck.processBlock(latencyBuffer, latencyMidi);
    require(rms(latencyBuffer, 0, 1024) == 0.0f
            && rms(latencyBuffer, 1024, 2048) > 0.001f,
            "Spectral processor output must match the 1024-sample host latency");
    require(dry.getAPVTS().getRawParameterValue("spectral_mix")->load() == 0.0f,
            "Spectral wet mix must default to transparent processing");

    set(shifted, "spectral_shift", 12.0f);
    set(shifted, "spectral_mix", 1.0f);
    const auto reference = render(dry, 12000, 57, 1.0f);
    const auto effected = render(shifted, 12000, 57, 1.0f);
    require(rms(effected, 3000, 12000) > 0.01f,
            "Integrated spectral engine must preserve audible output");
    double difference = 0.0;
    for (int i = 3000; i < 12000; ++i)
        difference += std::abs(reference.getSample(0, i) - effected.getSample(0, i));
    require(difference > 5.0,
            "Spectral shift and wet mix must change the rendered plugin signal");
}

void testSampleIntegration()
{
    const auto file = juce::File::getCurrentWorkingDirectory().getChildFile(
        "coresynth-sample-test-" + juce::Uuid().toString() + ".wav");
    struct Cleanup
    {
        juce::File file;
        ~Cleanup() { file.deleteFile(); }
    } cleanup { file };
    juce::MemoryOutputStream wav;
    constexpr int frames = 4800;
    wav.write("RIFF", 4);
    wav.writeInt(36 + frames * 4);
    wav.write("WAVEfmt ", 8);
    wav.writeInt(16);
    wav.writeShort(1);
    wav.writeShort(2);
    wav.writeInt(48000);
    wav.writeInt(48000 * 4);
    wav.writeShort(4);
    wav.writeShort(16);
    wav.write("data", 4);
    wav.writeInt(frames * 4);
    for (int i = 0; i < frames; ++i)
    {
        const auto wave = std::sin(juce::MathConstants<double>::twoPi * 100.0 * i / 48000.0);
        wav.writeShort(static_cast<short>(wave * (i < frames / 2 ? 24000.0 : 8000.0)));
        wav.writeShort(static_cast<short>(wave * (i < frames / 2 ? 8000.0 : 2500.0)));
    }
    require(file.replaceWithData(wav.getData(), wav.getDataSize()), "Create WAV fixture");

    CORESynthAudioProcessor source;
    init(source, 48000.0);
    set(source, "sustain", 1.0f);
    require(source.loadSample(-1, file).failed(), "Invalid oscillator must fail");
    require(source.loadSample(0, file).wasOk(), "WAV sample must load");
    require(source.getSampleForDisplay(0) && source.getSampleForDisplay(0)->numFrames() == frames,
            "Display must receive immutable decoded data");
    require(source.loadSample(1, file).wasOk() && source.loadSample(2, file).wasOk()
            && source.loadSample(samplerSlot, file).wasOk(),
            "Every sample slot must accept a WAV");
    require(source.loadSample(static_cast<int>(sampleSlotCount), file).failed(),
            "Sample slot past the sampler must fail");
    const auto crossings = [](const juce::AudioBuffer<float>& buffer)
    {
        int count = 0;
        for (int i = 2501; i < buffer.getNumSamples(); ++i)
            if (buffer.getSample(0, i - 1) <= 0.0f && buffer.getSample(0, i) > 0.0f)
                ++count;
        return count;
    };
    for (int oscillator = 1; oscillator <= 3; ++oscillator)
    {
        CORESynthAudioProcessor low, high;
        const auto prefix = "osc" + juce::String(oscillator);
        for (auto* synth : { &low, &high })
        {
            init(*synth, 48000.0);
            set(*synth, "osc1_level", 0.0f);
            set(*synth, (prefix + "_level").toRawUTF8(), 1.0f);
            set(*synth, (prefix + "_sample_enabled").toRawUTF8(), 1.0f);
            set(*synth, (prefix + "_sample_loop").toRawUTF8(), 1.0f);
            set(*synth, "sustain", 1.0f);
            require(synth->loadSample(oscillator - 1, file).wasOk(), "Load oscillator sample");
        }
        const auto lowAudio = render(low, 24000, 60, 1.0f);
        const auto highAudio = render(high, 24000, 72, 1.0f);
        const auto lowCrossings = crossings(lowAudio);
        const auto highCrossings = crossings(highAudio);
        require(lowCrossings > 30 && std::abs(highCrossings - 2 * lowCrossings) <= 2,
                "Each sample oscillator must track MIDI note pitch");
    }
    {
        CORESynthAudioProcessor drySample, wetSample;
        for (auto* instrument : { &drySample, &wetSample })
        {
            init(*instrument, 48000);
            require(instrument->loadSample(0, file).wasOk(), "Rack sample fixture must load");
            set(*instrument, "osc1_sample_enabled", 1);
            set(*instrument, "osc1_sample_loop", 1);
            set(*instrument, "sustain", 1);
        }
        set(wetSample, "rack_enabled", 1);
        set(wetSample, "rack1_type", 1);
        set(wetSample, "rack1_enabled", 1);
        set(wetSample, "rack1_drive", 8);
        const auto dryAudio = render(drySample, 6000, 60, 1.0f);
        const auto wetAudio = render(wetSample, 6000, 60, 1.0f);
        double difference = 0;
        for (int i = 2500; i < 6000; ++i)
            difference += std::abs(dryAudio.getSample(0, i) - wetAudio.getSample(0, i));
        require(difference > 10, "Rack must process sample oscillator audio");
    }
    set(source, "osc1_sample_enabled", 1.0f);
    set(source, "osc1_sample_loop", 1.0f);
    const auto base = render(source, 12000, 60, 1.0f, 11900);
    require(channelRms(base, 0, 5000, 11000) > 0.01f
            && channelRms(base, 0, 5000, 11000) > 2.5f * channelRms(base, 1, 5000, 11000),
            "Looped sample must play actual stereo audio");

    set(source, "osc1_sample_enabled", 1.0f);
    set(source, "osc1_sample_loop", 1.0f);
    set(source, "osc1_granular_enabled", 1.0f);
    set(source, "sustain", 1.0f);
    std::atomic<bool> running { true };
    std::thread audioThread([&]
    {
        juce::AudioBuffer<float> buffer(2, 256);
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 0);
        while (running.load())
        {
            source.processBlock(buffer, midi);
            midi.clear();
        }
    });
    bool loadsSucceeded = true;
    for (int i = 0; i < 50; ++i)
        loadsSucceeded = loadsSucceeded && source.loadSample(i % 3, file).wasOk();
    running.store(false);
    audioThread.join();
    require(loadsSucceeded, "Sample replacement during playback must succeed");
    set(source, "osc1_granular_enabled", 0.0f);

    juce::MemoryBlock state;
    source.getStateInformation(state);
    require(file.deleteFile(), "Remove original WAV before restore");
    require(source.loadSample(0, file).failed(), "Missing sample must report an error");
    auto originalXml = juce::AudioProcessor::getXmlFromBinary(state.getData(), static_cast<int>(state.getSize()));
    require(originalXml != nullptr, "Sample state XML must be readable");
#if defined(CORE_SYNTH_TESTING)
    CORESynthAudioProcessor edited;
    juce::MemoryBlock replacementState;
    init(edited, 48000.0);
    require(file.replaceWithData(wav.getData(), wav.getDataSize()) && edited.loadSample(0, file).wasOk()
            && file.deleteFile(), "Prepare an old sample before restoring");
    set(edited, "master", 0.1f);
    {
        auto block = CORESynthStateRestoreTestAccess::blockSamplePublication(edited);
        edited.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
        require(std::abs(edited.getAPVTS().getRawParameterValue("master")->load() - 1.0f) < 0.0001f,
                "State parameters must be restored before setStateInformation returns");
        require(edited.isStateRestorePending(), "Sample decoding must be pending for this test");
        require(edited.getSampleForDisplay(0) == nullptr
                && rms(render(edited, 2400, 60, 1.0f, 2300), 0, 2400) < 0.000001f,
                "Pending restore must not display or play the previous sample");
        set(edited, "master", 0.37f);
        juce::MemoryBlock editedState;
        edited.getStateInformation(editedState);
        auto xml = juce::AudioProcessor::getXmlFromBinary(editedState.getData(),
                                                          static_cast<int>(editedState.getSize()));
        require(xml != nullptr && xml->getStringAttribute("sample1_data") == originalXml->getStringAttribute("sample1_data"),
                "Saving during sample restore must retain the queued sample");
        const auto tree = juce::ValueTree::fromXml(*xml);
        require(std::abs(static_cast<float>(tree.getChildWithProperty("id", "master").getProperty("value")) - 0.37f) < 0.0001f,
                "Saving during sample restore must capture later parameter edits");

        juce::MemoryBlock replacement(wav.getData(), wav.getDataSize());
        static_cast<unsigned char*>(replacement.getData())[44] = 255;
        require(file.replaceWithData(replacement.getData(), replacement.getSize()), "Create replacement WAV");
        require(edited.loadSample(0, file).wasOk(), "Replace sample while restoration is pending");
        require(edited.getSampleForDisplay(0) != nullptr
                && rms(render(edited, 6000, 60, 1.0f, 5900), 2000, 5000) > 0.001f,
                "A later user sample must play while older restore decoding remains pending");
        edited.getStateInformation(editedState);
        replacementState = editedState;
        xml = juce::AudioProcessor::getXmlFromBinary(editedState.getData(), static_cast<int>(editedState.getSize()));
        require(xml != nullptr && xml->getStringAttribute("sample1_data") != originalXml->getStringAttribute("sample1_data")
                && xml->getStringAttribute("sample2_data") == originalXml->getStringAttribute("sample2_data"),
                "Saving must merge later sample replacements with pending sample blobs");
        require(file.deleteFile(), "Remove replacement WAV");
    }
    for (int i = 0; i < 500 && edited.isStateRestorePending(); ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    require(!edited.isStateRestorePending()
            && std::abs(edited.getAPVTS().getRawParameterValue("master")->load() - 0.37f) < 0.0001f
            && edited.getSampleForDisplay(0) && edited.getSampleForDisplay(0)->channelData(0)[0] > 0.007f,
            "Worker must not overwrite later parameter edits or sample replacements");

    CORESynthAudioProcessor superseded;
    const auto buffers = CORESynthStateRestoreTestAccess::stateSlotBuffers(superseded);
    require(buffers[0] != nullptr && buffers[1] != nullptr && buffers[2] != nullptr
            && buffers[0] != buffers[1] && buffers[0] != buffers[2] && buffers[1] != buffers[2],
            "Restore slots must have independent preallocated buffers");
    {
        auto block = CORESynthStateRestoreTestAccess::blockSamplePublication(superseded);
        superseded.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
        require(CORESynthStateRestoreTestAccess::stateSlotBuffers(superseded) == buffers,
                "Restores must reuse preallocated buffers");
        for (int i = 0; i < 500 && !CORESynthStateRestoreTestAccess::workerHasQueuedState(superseded); ++i)
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        require(CORESynthStateRestoreTestAccess::workerHasQueuedState(superseded),
                "Worker must begin decoding the older restore");
        superseded.setStateInformation(replacementState.getData(), static_cast<int>(replacementState.getSize()));
        require(CORESynthStateRestoreTestAccess::stateSlotBuffers(superseded) == buffers,
                "Overlapping restores must not replace the slot buffers");
        juce::MemoryBlock saved;
        superseded.getStateInformation(saved);
        auto savedXml = juce::AudioProcessor::getXmlFromBinary(saved.getData(), static_cast<int>(saved.getSize()));
        auto replacementXml = juce::AudioProcessor::getXmlFromBinary(replacementState.getData(),
                                                                    static_cast<int>(replacementState.getSize()));
        require(savedXml != nullptr && replacementXml != nullptr
                && savedXml->getStringAttribute("sample1_data") == replacementXml->getStringAttribute("sample1_data"),
                "Saving must retain the newest queued sample when restores overlap");
        const char tooLarge = 0;
        superseded.setStateInformation(&tooLarge, 16 * 1024 * 1024 + 1);
        superseded.getStateInformation(saved);
        savedXml = juce::AudioProcessor::getXmlFromBinary(saved.getData(), static_cast<int>(saved.getSize()));
        require(superseded.getSampleError(0).isNotEmpty() && savedXml != nullptr
                && savedXml->getStringAttribute("sample1_data") == replacementXml->getStringAttribute("sample1_data"),
                "A rejected restore must report failure and preserve the accepted pending sample");
    }
    for (int i = 0; i < 500 && superseded.isStateRestorePending(); ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    require(!superseded.isStateRestorePending() && superseded.getSampleForDisplay(0)
            && superseded.getSampleForDisplay(0)->channelData(0)[0] > 0.007f
            && superseded.getSampleError(0).isNotEmpty(),
            "A rejected restore must report the error without muting the last accepted sample");
    require(CORESynthStateRestoreTestAccess::stateSlotBuffers(superseded) == buffers,
            "Completed restores must retain the preallocated buffers");
    restore(superseded, replacementState);
    require(superseded.getSampleForDisplay(0)
            && superseded.getSampleForDisplay(0)->channelData(0)[0] > 0.007f,
            "A subsequent valid restore must recover the newest sample");

    juce::MemoryBlock beforeRejected;
    superseded.getStateInformation(beforeRejected);
    {
        auto block = CORESynthStateRestoreTestAccess::blockSamplePublication(superseded);
        const auto slots = CORESynthStateRestoreTestAccess::blockAvailableSlots(superseded);
        superseded.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
        juce::MemoryBlock afterQueueFailure;
        superseded.getStateInformation(afterQueueFailure);
        const bool rejected = superseded.getSampleError(0).isNotEmpty()
                           && superseded.getSampleForDisplay(0) != nullptr
                           && beforeRejected == afterQueueFailure;
        CORESynthStateRestoreTestAccess::unblockSlots(superseded, slots);
        require(rejected, "A full restore queue must report failure without silently changing retained state");
    }
    const char unused = 0;
    superseded.setStateInformation(&unused, 16 * 1024 * 1024 + 1);
    juce::MemoryBlock afterRejected;
    superseded.getStateInformation(afterRejected);
    require(superseded.getSampleError(0).isNotEmpty() && beforeRejected == afterRejected
            && superseded.getSampleForDisplay(0) != nullptr,
            "An oversized restore must report failure and retain the prior sample and state");
#endif
    CORESynthAudioProcessor restored;
    restored.prepareToPlay(48000.0, 256);
    restored.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    juce::MemoryBlock pending;
    restored.getStateInformation(pending);
    auto pendingXml = juce::AudioProcessor::getXmlFromBinary(pending.getData(), static_cast<int>(pending.getSize()));
    require(originalXml != nullptr && pendingXml != nullptr
            && originalXml->getStringAttribute("sample1_data") == pendingXml->getStringAttribute("sample1_data"),
            "Pending restore must preserve the embedded sample");
    for (int i = 0; i < 500 && restored.isStateRestorePending(); ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    require(!restored.isStateRestorePending() && restored.getSampleForDisplay(0)
            && restored.getSampleForDisplay(1) && restored.getSampleForDisplay(2)
            && restored.getSampleForDisplay(samplerSlot),
            "Embedded samples must restore without their original files");
    running.store(true);
    std::thread restoreAudio([&]
    {
        juce::AudioBuffer<float> buffer(2, 256);
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 0);
        while (running.load())
        {
            restored.processBlock(buffer, midi);
            midi.clear();
        }
        midi.addEvent(juce::MidiMessage::allNotesOff(1), 0);
        for (int i = 0; i < 24; ++i)
        {
            restored.processBlock(buffer, midi);
            midi.clear();
        }
    });
    const auto queueRestores = [&]
    {
        for (int i = 0; i < 30; ++i)
            restored.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    };
    std::thread firstRestore(queueRestores), secondRestore(queueRestores);
    firstRestore.join();
    secondRestore.join();
    restore(restored, state);
    running.store(false);
    restoreAudio.join();
    require(restored.getSampleForDisplay(0) && restored.getSampleError(0).isEmpty(),
            "Concurrent state restores must recover and retain valid sample data");
    const auto restoredAudio = render(restored, 12000, 60, 1.0f, 11900);
    require(channelRms(restoredAudio, 0, 5000, 11000) > 0.01f,
            "Restored sample must remain audible");

    set(restored, "osc1_sample_loop", 0.0f);
    const auto oneShot = render(restored, 12000, 60, 1.0f, 11900);
    require(channelRms(oneShot, 0, 9000, 11500) < 0.00001f,
            "One-shot sample must stop after its end");
    set(restored, "osc1_sample_loop", 1.0f);
    set(restored, "osc1_sample_position", 0.5f);
    const auto scanned = render(restored, 12000, 60, 1.0f, 11900);
    double difference = 0.0;
    for (int i = 6000; i < 10000; ++i)
        difference += std::abs(scanned.getSample(0, i) - restoredAudio.getSample(0, i));
    require(difference > 10.0, "Sample position must scan actual audio");
    set(restored, "osc1_sample_position", 0.0f);
    set(restored, "mod_route1_source", 3.0f);
    set(restored, "mod_route1_sample_destination", 1.0f);
    set(restored, "mod_route1_depth", 0.5f);
    const auto modulated = render(restored, 12000, 60, 1.0f, 11900);
    difference = 0.0;
    for (int i = 6000; i < 10000; ++i)
        difference += std::abs(modulated.getSample(0, i) - restoredAudio.getSample(0, i));
    require(difference > 10.0, "Sample route must modulate scan position");

    auto invalidXml = juce::AudioProcessor::getXmlFromBinary(state.getData(), static_cast<int>(state.getSize()));
    require(invalidXml != nullptr, "Sample state XML must be readable");
    invalidXml->setAttribute("sample1_data", "not-base64");
    juce::MemoryBlock invalidState;
    juce::AudioProcessor::copyXmlToBinary(*invalidXml, invalidState);
    restore(restored, invalidState);
    require(restored.getSampleForDisplay(0) == nullptr && restored.getSampleError(0).isNotEmpty(),
            "Invalid embedded data must report an error and not play stale audio");
    juce::MemoryBlock preservedInvalid;
    restored.getStateInformation(preservedInvalid);
    auto preservedXml = juce::AudioProcessor::getXmlFromBinary(
        preservedInvalid.getData(), static_cast<int>(preservedInvalid.getSize()));
    require(preservedXml != nullptr && preservedXml->getStringAttribute("sample1_data") == "not-base64",
            "Invalid embedded data must not be silently discarded");
}

void testGranularIntegration()
{
    const char* enabledIds[] { "osc1_granular_enabled", "osc2_granular_enabled", "osc3_granular_enabled" };
    const char* sizeIds[] { "osc1_grain_size", "osc2_grain_size", "osc3_grain_size" };
    const char* densityIds[] { "osc1_grain_density", "osc2_grain_density", "osc3_grain_density" };
    const char* positionIds[] { "osc1_grain_position", "osc2_grain_position", "osc3_grain_position" };
    const char* pitchIds[] { "osc1_grain_pitch", "osc2_grain_pitch", "osc3_grain_pitch" };
    CORESynthAudioProcessor source, restored;
    for (int i = 0; i < 3; ++i)
    {
        require(source.getAPVTS().getParameter(enabledIds[i]) != nullptr
                && source.getAPVTS().getParameter(sizeIds[i]) != nullptr
                && source.getAPVTS().getParameter(densityIds[i]) != nullptr
                && source.getAPVTS().getParameter(positionIds[i]) != nullptr
                && source.getAPVTS().getParameter(pitchIds[i]) != nullptr,
                "Each main oscillator must expose stable granular parameters");
        require(source.getAPVTS().getRawParameterValue(enabledIds[i])->load() < 0.5f,
                "Granular mode must default off to preserve regular sample playback");
    }

    set(source, enabledIds[0], 1.0f);
    set(source, sizeIds[0], 235.0f);
    set(source, densityIds[0], 63.0f);
    set(source, positionIds[0], 0.72f);
    set(source, pitchIds[0], -11.5f);
    auto* sizeParameter = source.getAPVTS().getParameter(sizeIds[0]);
    sizeParameter->setValueNotifyingHost(sizeParameter->convertTo0to1(250.0f));
    require(std::abs(source.getAPVTS().getRawParameterValue(sizeIds[0])->load() - 250.0f) < 0.01f,
            "New grain controls must preserve normalized host automation semantics");
    juce::MemoryBlock state;
    source.getStateInformation(state);
    restore(restored, state);
    for (int i = 0; i < 3; ++i)
        require(std::abs(restored.getAPVTS().getRawParameterValue(enabledIds[i])->load()
                         - (i == 0 ? 1.0f : 0.0f)) < 0.001f,
                "Granular mode state must round-trip");
    require(std::abs(restored.getAPVTS().getRawParameterValue(sizeIds[0])->load() - 250.0f) < 0.01f
            && std::abs(restored.getAPVTS().getRawParameterValue(densityIds[0])->load() - 63.0f) < 0.01f
            && std::abs(restored.getAPVTS().getRawParameterValue(positionIds[0])->load() - 0.72f) < 0.01f
            && std::abs(restored.getAPVTS().getRawParameterValue(pitchIds[0])->load() + 11.5f) < 0.01f,
            "Granular controls must round-trip their independent values");

    auto oldState = source.getAPVTS().copyState();
    for (int i = 0; i < 3; ++i)
        for (const auto* id : { enabledIds[i], sizeIds[i], densityIds[i], positionIds[i], pitchIds[i] })
            oldState.removeChild(oldState.getChildWithProperty("id", id), nullptr);
    juce::MemoryBlock oldData;
    auto xml = oldState.createXml();
    juce::AudioProcessor::copyXmlToBinary(*xml, oldData);
    restore(restored, oldData);
    for (int i = 0; i < 3; ++i)
        require(restored.getAPVTS().getRawParameterValue(enabledIds[i])->load() < 0.5f
                && std::abs(restored.getAPVTS().getRawParameterValue(sizeIds[i])->load() - 100.0f) < 0.01f
                && std::abs(restored.getAPVTS().getRawParameterValue(densityIds[i])->load() - 20.0f) < 0.01f
                && restored.getAPVTS().getRawParameterValue(positionIds[i])->load() < 0.001f
                && std::abs(restored.getAPVTS().getRawParameterValue(pitchIds[i])->load()) < 0.01f,
                "Older sessions must migrate to disabled granular mode and documented defaults");
    source.loadFactoryPreset(0);
    for (int i = 0; i < 3; ++i)
        require(source.getAPVTS().getRawParameterValue(enabledIds[i])->load() < 0.5f
                && std::abs(source.getAPVTS().getRawParameterValue(sizeIds[i])->load() - 100.0f) < 0.01f
                && std::abs(source.getAPVTS().getRawParameterValue(densityIds[i])->load() - 20.0f) < 0.01f
                && source.getAPVTS().getRawParameterValue(positionIds[i])->load() < 0.001f
                && std::abs(source.getAPVTS().getRawParameterValue(pitchIds[i])->load()) < 0.01f,
                "Factory presets must reset granular mode and controls to defaults");

    const auto sampleFile = juce::File::getCurrentWorkingDirectory().getChildFile(
        "coresynth-granular-integration-" + juce::Uuid().toString() + ".wav");
    struct Cleanup
    {
        juce::File file;
        ~Cleanup() { file.deleteFile(); }
    } cleanup { sampleFile };
    juce::MemoryOutputStream wav;
    constexpr int frames = 4800;
    wav.write("RIFF", 4);
    wav.writeInt(36 + frames * 4);
    wav.write("WAVEfmt ", 8);
    wav.writeInt(16);
    wav.writeShort(1);
    wav.writeShort(2);
    wav.writeInt(48000);
    wav.writeInt(48000 * 4);
    wav.writeShort(4);
    wav.writeShort(16);
    wav.write("data", 4);
    wav.writeInt(frames * 4);
    for (int i = 0; i < frames; ++i)
    {
        const auto wave = std::sin(juce::MathConstants<double>::twoPi * 440.0 * i / 48000.0);
        const auto gain = i < frames / 2 ? 0.72 : 0.18;
        wav.writeShort(static_cast<short>(wave * gain * 30000.0));
        wav.writeShort(static_cast<short>(wave * gain * 24000.0));
    }
    require(sampleFile.replaceWithData(wav.getData(), wav.getDataSize()),
            "Create granular WAV fixture");

    const auto renderMode = [&sampleFile](bool granular, float size, float density,
                                          float position, float pitch)
    {
        CORESynthAudioProcessor synth;
        init(synth, 48000.0);
        set(synth, "sustain", 1.0f);
        set(synth, "osc1_sample_enabled", 1.0f);
        set(synth, "osc1_sample_loop", 1.0f);
        set(synth, "osc1_granular_enabled", granular ? 1.0f : 0.0f);
        set(synth, "osc1_grain_size", size);
        set(synth, "osc1_grain_density", density);
        set(synth, "osc1_grain_position", position);
        set(synth, "osc1_grain_pitch", pitch);
        require(synth.loadSample(0, sampleFile).wasOk(), "Load granular WAV fixture");
        return render(synth, 12000, 60, 1.0f);
    };
    const auto ordinary = renderMode(false, 100.0f, 20.0f, 0.0f, 0.0f);
    const auto legacyWithUnusedControls = renderMode(false, 20.0f, 0.0f, 1.0f, 12.0f);
    const auto granular = renderMode(true, 100.0f, 20.0f, 0.0f, 0.0f);
    require(rms(ordinary, 2400, 10000) > 0.01f && rms(granular, 2400, 10000) > 0.01f,
            "Both legacy sample and granular modes must produce audible output");
    double modeDifference = 0.0;
    double disabledDifference = 0.0;
    for (int i = 0; i < ordinary.getNumSamples(); ++i)
    {
        modeDifference += std::abs(ordinary.getSample(0, i) - granular.getSample(0, i));
        disabledDifference += std::abs(ordinary.getSample(0, i) - legacyWithUnusedControls.getSample(0, i));
    }
    require(modeDifference > 1.0, "Granular mode must render grains instead of the legacy sample stream");
    require(disabledDifference < 0.0001,
            "Granular controls must not alter legacy sample playback while granular mode is off");

    const auto moved = renderMode(true, 100.0f, 20.0f, 1.0f, 0.0f);
    const auto pitched = renderMode(true, 100.0f, 20.0f, 0.0f, 12.0f);
    const auto sparse = renderMode(true, 100.0f, 0.0f, 0.0f, 0.0f);
    const auto shortGrains = renderMode(true, 20.0f, 20.0f, 0.0f, 0.0f);
    const auto audioDifference = [](const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
    {
        double difference = 0.0;
        for (int i = 0; i < a.getNumSamples(); ++i)
            difference += std::abs(a.getSample(0, i) - b.getSample(0, i));
        return difference;
    };
    require(audioDifference(granular, moved) > 1.0, "Grain position must move the source read region");
    require(audioDifference(granular, pitched) > 1.0, "Grain pitch must change the source read rate");
    require(audioDifference(granular, sparse) > 1.0, "Grain density must change launch scheduling");
    require(audioDifference(granular, shortGrains) > 1.0, "Grain size must change the window duration");

    for (const bool replaceSample : { false, true })
    {
        CORESynthAudioProcessor synth;
        init(synth, 48000.0);
        set(synth, "sustain", 1.0f);
        set(synth, "release", 2.0f);
        set(synth, "osc1_sample_enabled", 1.0f);
        set(synth, "osc1_sample_loop", 1.0f);
        set(synth, "osc1_grain_size", 20.0f);
        set(synth, "osc1_grain_density", 200.0f);
        set(synth, "osc1_granular_enabled", replaceSample ? 1.0f : 0.0f);
        require(synth.loadSample(0, sampleFile).wasOk(), "Load release fixture");
        const auto beforeRelease = render(synth, 4096, 60, 1.0f, 4000);
        require(rms(beforeRelease, 2000, 3900) > 0.001f, "Release fixture must be audible");
        if (replaceSample)
            require(synth.loadSample(0, sampleFile).wasOk(), "Replace sample during release");
        else
            set(synth, "osc1_granular_enabled", 1.0f);
        juce::AudioBuffer<float> tail(2, 4096);
        juce::MidiBuffer empty;
        synth.processBlock(tail, empty);
        require(rms(tail, 1500, 4096) < 0.000001f,
                "Sample replacement or enabling granular mode during release must not restart launches");
        const auto nextNote = render(synth, 4096, 62, 1.0f);
        require(rms(nextNote, 2000, 4096) > 0.001f,
                "A new note must start grains after a released voice");
    }

    CORESynthAudioProcessor rateCheck;
    require(rateCheck.hasGranularPreparationError(), "Unprepared granular engine must report its status");
    rateCheck.prepareToPlay(7000.0, 128);
    require(rateCheck.hasGranularPreparationError(), "Unsupported sample rate must report granular preparation failure");
    rateCheck.prepareToPlay(48000.0, 128);
    require(!rateCheck.hasGranularPreparationError(), "Successful reprepare must clear granular preparation failure");
}

void benchmarkGranular()
{
    const auto file = juce::File::getCurrentWorkingDirectory().getChildFile(
        "coresynth-grain-benchmark-" + juce::Uuid().toString() + ".wav");
    struct Cleanup { juce::File file; ~Cleanup() { file.deleteFile(); } } cleanup { file };
    juce::MemoryOutputStream wav;
    constexpr int frames = 4800, blockSize = 256, blocks = 563;
    wav.write("RIFF", 4);
    wav.writeInt(36 + frames * 4);
    wav.write("WAVEfmt ", 8);
    wav.writeInt(16);
    wav.writeShort(1);
    wav.writeShort(2);
    wav.writeInt(48000);
    wav.writeInt(48000 * 4);
    wav.writeShort(4);
    wav.writeShort(16);
    wav.write("data", 4);
    wav.writeInt(frames * 4);
    for (int i = 0; i < frames; ++i)
    {
        const auto v = static_cast<short>(20000.0 * std::sin(juce::MathConstants<double>::twoPi * 440.0 * i / 48000.0));
        wav.writeShort(v);
        wav.writeShort(v);
    }
    require(file.replaceWithData(wav.getData(), wav.getDataSize()), "Create benchmark WAV");
    CORESynthAudioProcessor synth;
    init(synth, 48000.0);
    set(synth, "sustain", 1.0f);
    for (int i = 1; i <= 3; ++i)
    {
        const auto prefix = "osc" + juce::String(i);
        require(synth.loadSample(i - 1, file).wasOk(), "Load benchmark WAV");
        set(synth, (prefix + "_level").toRawUTF8(), 0.3f);
        set(synth, (prefix + "_sample_enabled").toRawUTF8(), 1.0f);
        set(synth, (prefix + "_sample_loop").toRawUTF8(), 1.0f);
        set(synth, (prefix + "_granular_enabled").toRawUTF8(), 1.0f);
        set(synth, (prefix + "_grain_size").toRawUTF8(), 500.0f);
        set(synth, (prefix + "_grain_density").toRawUTF8(), 200.0f);
    }
    juce::AudioBuffer<float> buffer(2, blockSize);
    juce::MidiBuffer midi;
    for (int i = 0; i < 16; ++i)
        midi.addEvent(juce::MidiMessage::noteOn(1, 48 + i, 1.0f), 0);
    synth.processBlock(buffer, midi);
    midi.clear();
    for (int i = 0; i < 200; ++i)
        synth.processBlock(buffer, midi);
    double worstMs = 0.0;
    const auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < blocks; ++i)
    {
        const auto blockStart = std::chrono::steady_clock::now();
        synth.processBlock(buffer, midi);
        const auto ms = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - blockStart).count();
        worstMs = std::max(worstMs, ms);
    }
    const auto seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    const auto audioSeconds = static_cast<double>(blocks * blockSize) / 48000.0;
    std::cout << "16 voices, 3 OSC, 500 ms, 200 grains/s, 48 kHz, 256 frames; rendered "
              << audioSeconds << " s in " << seconds << " s; wall/audio "
              << seconds / audioSeconds << "; mean block " << seconds * 1000.0 / blocks
              << " ms; max block " << worstMs << " ms; block budget 5.333 ms\n";
}

void testWavetableIntegration()
{
    constexpr const char* enableIds[] { "osc1_wavetable", "osc2_wavetable", "osc3_wavetable" };
    constexpr const char* positionIds[] { "osc1_wt_position", "osc2_wt_position", "osc3_wt_position" };
    CORESynthAudioProcessor source, restored;
    for (int i = 0; i < 3; ++i)
    {
        require(source.getAPVTS().getParameter(enableIds[i])->getDefaultValue() == 0.0f
                && source.getAPVTS().getParameter(positionIds[i])->getDefaultValue() == 0.0f,
                "Wavetable parameters must default off and at frame zero");
        set(source, enableIds[i], 1.0f);
        set(source, positionIds[i], 0.25f * static_cast<float>(i + 1));
    }
    juce::MemoryBlock state;
    source.getStateInformation(state);
    restore(restored, state);
    for (int i = 0; i < 3; ++i)
        require(restored.getAPVTS().getRawParameterValue(enableIds[i])->load() == 1.0f
                && std::abs(restored.getAPVTS().getRawParameterValue(positionIds[i])->load()
                            - 0.25f * static_cast<float>(i + 1)) < 0.00001f,
                "Wavetable settings must round-trip");

    auto oldState = source.getAPVTS().copyState();
    for (int i = 0; i < 3; ++i)
    {
        oldState.removeChild(oldState.getChildWithProperty("id", enableIds[i]), nullptr);
        oldState.removeChild(oldState.getChildWithProperty("id", positionIds[i]), nullptr);
    }
    juce::MemoryBlock oldData;
    auto xml = oldState.createXml();
    juce::AudioProcessor::copyXmlToBinary(*xml, oldData);
    restore(restored, oldData);
    for (int i = 0; i < 3; ++i)
        require(restored.getAPVTS().getRawParameterValue(enableIds[i])->load() == 0.0f
                && restored.getAPVTS().getRawParameterValue(positionIds[i])->load() == 0.0f,
                "Old state must reset missing wavetable settings");
    source.loadFactoryPreset(0);
    for (int i = 0; i < 3; ++i)
        require(source.getAPVTS().getRawParameterValue(enableIds[i])->load() == 0.0f
                && source.getAPVTS().getRawParameterValue(positionIds[i])->load() == 0.0f,
                "Factory presets must reset wavetable settings");

    for (int engine = 0; engine < 4; ++engine)
    {
        auto* parameter = source.getAPVTS().getParameter("osc1_engine");
        parameter->setValueNotifyingHost(static_cast<float>(engine) / 3.0f);
        require(source.getAPVTS().getRawParameterValue("osc1_engine")->load() == static_cast<float>(engine),
                "Legacy engine automation normalization must remain unchanged");
    }
    auto* extendedEngine = source.getAPVTS().getParameter("osc1_engine_ext");
    require(extendedEngine != nullptr && extendedEngine->getNumSteps() == 3,
            "Extended engines must use a separate parameter and preserve legacy automation range");

    const auto testRackIntegration = []()
    {
        CORESynthAudioProcessor synth;
        auto& params = synth.getAPVTS();
        require(std::abs(synth.getTailLengthSeconds() - 10.0) < 0.00001,
                "Default rack must preserve the legacy tail length");
        auto* type = params.getParameter("rack1_type");
        require(type != nullptr && type->getNumSteps() == 128,
                "Rack effect automation range must remain fixed");
        for (int value = 0; value <= 10; ++value)
            require(std::abs(type->convertTo0to1(static_cast<float>(value)) - value / 127.0f) < 1e-6f,
                    "Rack type normalized values must stay fixed");
        require(std::abs(params.getParameter("rack1_drive")->convertTo0to1(10.0f) - 0.5f) < 1e-6f
                && std::abs(params.getParameter("rack1_time")->convertTo0to1(1000.5f) - 0.5f) < 1e-6f,
                "Existing rack parameter ranges must stay fixed");
        {
            CORESynthAudioProcessor eq;
            set(eq, "rack_enabled", 1);
            set(eq, "rack1_enabled", 1);
            set(eq, "rack1_type", 9);
            set(eq, "rack1_eq2_gain", 12);
            coresynth::effects::EffectsRackIntegration adapter(eq.getAPVTS());
            const auto response = [&adapter]()
            {
                double inEnergy = 0, outEnergy = 0;
                for (int i = 0; i < 10000; ++i)
                {
                    float l = static_cast<float>(std::sin(juce::MathConstants<double>::twoPi * 1000 * i / 48000));
                    float r = -l * 0.5f;
                    const float input = l;
                    adapter.process(&l, &r, 1);
                    require(std::isfinite(l) && std::isfinite(r), "EQ adapter finite output");
                    if (i >= 5000)
                    {
                        require(std::abs(r + 0.5f * l) < 1e-5f, "EQ adapter stereo output");
                        inEnergy += input * input; outEnergy += l * l;
                    }
                }
                return std::sqrt(outEnergy / inEnergy);
            };
            adapter.prepare(48000);
            require(response() > 3.9, "Parametric EQ must process audio");
            set(eq, "rack1_type", 10);
            set(eq, "rack1_graphic4_gain", -12);
            adapter.prepare(48000);
            require(response() < 0.26, "Graphic EQ must process audio");
            CORESynthAudioProcessor reference;
            set(reference, "rack_enabled", 1);
            set(reference, "rack1_enabled", 1);
            set(reference, "rack1_type", 10);
            set(reference, "rack1_graphic4_gain", -12);
            coresynth::effects::EffectsRackIntegration unchanged(reference.getAPVTS());
            adapter.prepare(48000);
            unchanged.prepare(48000);
            for (int i = 0; i < 3000; ++i)
            {
                float l = static_cast<float>(std::sin(i * 0.13)), r = l, refL = l, refR = r;
                adapter.process(&l, &r, 1);
                unchanged.process(&refL, &refR, 1);
            }
            set(eq, "rack1_graphic4_gain", 12);
            float l = 0.25f, r = -0.125f;
            float refL = l, refR = r;
            adapter.process(&l, &r, 1);
            unchanged.process(&refL, &refR, 1);
            require(std::isfinite(l) && std::abs(l - refL) < 0.001f,
                    "EQ gain automation must be smoothed");
            require(response() > 3.9, "Smoothed EQ automation must reach target");
            adapter.prepare(7999);
            require(adapter.hasPreparationError(), "EQ below 8 kHz must bypass with error");
            l = 0.5f; r = -0.25f;
            adapter.process(&l, &r, 1);
            require(l == 0.5f && r == -0.25f, "Unsupported EQ rate must bypass");
            set(eq, "rack1_type", 0);
            adapter.process(&l, &r, 1);
            require(!adapter.hasPreparationError(), "Removing EQ must recover");
            set(eq, "rack1_type", 9);
            set(eq, "rack1_eq1_frequency", 18000);
            adapter.prepare(8000);
            require(!adapter.hasPreparationError(), "EQ frequency must clamp below Nyquist");
            set(eq, "rack1_eq1_q", 3);
            set(eq, "rack1_eq1_gain", -7);
            set(eq, "rack8_graphic5_gain", 6);
            juce::MemoryBlock state;
            eq.getStateInformation(state);
            CORESynthAudioProcessor restored;
            restore(restored, state);
            require(restored.getAPVTS().getRawParameterValue("rack1_type")->load() == 9
                    && std::abs(restored.getAPVTS().getRawParameterValue("rack1_eq1_frequency")->load() - 18000) < 0.1
                    && std::abs(restored.getAPVTS().getRawParameterValue("rack1_eq1_q")->load() - 3) < 0.001f
                    && std::abs(restored.getAPVTS().getRawParameterValue("rack1_eq1_gain")->load() + 7) < 0.001f
                    && std::abs(restored.getAPVTS().getRawParameterValue("rack8_graphic5_gain")->load() - 6) < 0.001f,
                    "EQ state round trip");
            auto old = eq.getAPVTS().copyState();
            for (int i = old.getNumChildren(); --i >= 0;)
            {
                auto id = old.getChild(i).getProperty("id").toString();
                if (id.contains("_eq") || id.contains("_graphic"))
                    old.removeChild(i, nullptr);
            }
            auto xml = old.createXml();
            juce::MemoryBlock legacy;
            juce::AudioProcessor::copyXmlToBinary(*xml, legacy);
            restore(restored, legacy);
            require(std::abs(restored.getAPVTS().getRawParameterValue("rack1_eq1_frequency")->load() - 200) < 0.01f
                    && std::abs(restored.getAPVTS().getRawParameterValue("rack1_eq1_q")->load() - 1) < 0.001f
                    && std::abs(restored.getAPVTS().getRawParameterValue("rack1_eq1_gain")->load()) < 0.001f
                    && std::abs(restored.getAPVTS().getRawParameterValue("rack8_graphic5_gain")->load()) < 0.001f,
                    "Legacy states must default EQ parameters");
            eq.loadFactoryPreset(0);
            require(std::abs(eq.getAPVTS().getRawParameterValue("rack1_eq1_frequency")->load() - 200) < 0.01f
                    && std::abs(eq.getAPVTS().getRawParameterValue("rack8_graphic5_gain")->load()) < 0.001f,
                    "Factory presets must reset EQ parameters");
        }
        {
            CORESynthAudioProcessor blockSynth, sampleSynth;
            const auto both = [&](const char* id, float value)
            {
                set(blockSynth, id, value);
                set(sampleSynth, id, value);
            };
            both("rack_enabled", 1);
            both("rack1_enabled", 1);
            both("rack1_type", 9);
            both("rack1_eq1_gain", 6);
            both("rack2_enabled", 1);
            both("rack2_type", 2);
            both("rack2_time", 4);
            both("rack2_feedback", 0.4f);
            coresynth::effects::EffectsRackIntegration blockRack(blockSynth.getAPVTS());
            coresynth::effects::EffectsRackIntegration sampleRack(sampleSynth.getAPVTS());
            blockRack.prepare(48000);
            sampleRack.prepare(48000);
            for (int block = 0; block < 40; ++block)
            {
                if (block == 4) both("rack1_eq1_gain", -6);
                if (block == 10) both("rack1_enabled", 0);
                if (block == 15) both("rack1_enabled", 1);
                if (block == 20) both("rack1_type", 10);
                if (block == 24) both("rack1_graphic3_gain", 8);
                if (block == 28) both("rack1_position", 3);
                if (block == 32) both("rack_enabled", 0);
                if (block == 36) both("rack_enabled", 1);
                std::array<float, 256> left {}, right {}, referenceLeft {}, referenceRight {};
                for (std::size_t n = 0; n < left.size(); ++n)
                {
                    left[n] = static_cast<float>(std::sin((block * 256 + static_cast<int>(n)) * 0.031) * 0.2);
                    right[n] = -0.5f * left[n];
                }
                referenceLeft = left;
                referenceRight = right;
                blockRack.process(left.data(), right.data(), static_cast<int>(left.size()));
                for (std::size_t n = 0; n < left.size(); ++n)
                    sampleRack.process(&referenceLeft[n], &referenceRight[n], 1);
                for (std::size_t n = 0; n < left.size(); ++n)
                    require(std::abs(left[n] - referenceLeft[n]) < 1e-6f
                            && std::abs(right[n] - referenceRight[n]) < 1e-6f,
                            "Block rack processing must match sample-by-sample processing");
            }
        }
        {
            CORESynthAudioProcessor filters;
            set(filters, "rack_enabled", 1);
            set(filters, "rack1_enabled", 1);
            set(filters, "rack1_filter_frequency", 1000);
            set(filters, "rack1_filter_q", 1);
            coresynth::effects::EffectsRackIntegration filterRack(filters.getAPVTS());
            const auto response = [&](int typeValue, double frequency)
            {
                set(filters, "rack1_type", static_cast<float>(typeValue));
                filterRack.prepare(48000);
                double inEnergy = 0, outEnergy = 0;
                for (int i = 0; i < 16000; ++i)
                {
                    float l = static_cast<float>(std::sin(juce::MathConstants<double>::twoPi
                                                          * frequency * i / 48000));
                    float r = -0.5f * l;
                    const double input = l;
                    filterRack.process(&l, &r, 1);
                    require(std::isfinite(l) && std::abs(r + 0.5f * l) < 1e-5f,
                            "Filter adapter stereo/finite output");
                    if (i >= 8000) { inEnergy += input * input; outEnergy += l * l; }
                }
                return std::sqrt(outEnergy / inEnergy);
            };
            require(response(5, 8000) < 0.02 && response(5, 100) > 0.99
                    && response(6, 100) < 0.02 && response(6, 8000) > 0.99
                    && response(7, 1000) > 0.99 && response(7, 100) < 0.11
                    && response(8, 1000) < 0.01 && response(8, 100) > 0.99,
                    "Plugin rack filter frequency responses");
            set(filters, "rack1_type", 5);
            set(filters, "rack1_filter_frequency", 20000);
            set(filters, "rack1_filter_q", 10);
            for (double rate : { 8000.0, 22050.0, 44100.0, 48000.0, 96000.0, 192000.0, 384000.0 })
            {
                filterRack.prepare(rate);
                require(!filterRack.hasPreparationError(), "Supported filter sample rate rejected");
                for (int i = 0; i < 128; ++i)
                {
                    float l = i == 0 ? 1.0f : 0.0f, r = -l;
                    filterRack.process(&l, &r, 1);
                    require(std::isfinite(l) && std::isfinite(r), "Filter sample-rate stability");
                }
            }
            filterRack.prepare(8000);
            require(!filterRack.hasPreparationError(), "8 kHz filter preparation");
            float l = 1, r = -1;
            filterRack.process(&l, &r, 1);
            require(std::isfinite(l) && std::isfinite(r), "Nyquist-clamped filter");
            filterRack.prepare(7999);
            require(filterRack.hasPreparationError(), "Unsupported filter rate must report error");
            l = 0.5f; r = -0.25f;
            filterRack.process(&l, &r, 1);
            require(l == 0.5f && r == -0.25f, "Unsupported filter rate must bypass");
            set(filters, "rack1_type", 0);
            filterRack.process(&l, &r, 1);
            require(!filterRack.hasPreparationError(), "Removing unsupported filter must recover");
            filterRack.prepare(48000);
            set(filters, "rack1_type", 5);
            set(filters, "rack1_filter_frequency", 1000);
            set(filters, "rack1_filter_q", 1);
            filterRack.prepare(48000);
            CORESynthAudioProcessor unchanged;
            set(unchanged, "rack_enabled", 1);
            set(unchanged, "rack1_enabled", 1);
            set(unchanged, "rack1_type", 5);
            set(unchanged, "rack1_filter_frequency", 1000);
            set(unchanged, "rack1_filter_q", 1);
            coresynth::effects::EffectsRackIntegration unchangedRack(unchanged.getAPVTS());
            unchangedRack.prepare(48000);
            for (int i = 0; i < 3000; ++i)
            {
                l = static_cast<float>(std::sin(i * 0.3)); r = l;
                float refL = l, refR = r;
                filterRack.process(&l, &r, 1);
                unchangedRack.process(&refL, &refR, 1);
                require(std::abs(l - refL) < 1e-5f, "Filter automation baseline");
            }
            set(filters, "rack1_filter_frequency", 10000);
            set(filters, "rack1_filter_q", 4);
            l = r = 0.5f;
            float refL = l, refR = r;
            filterRack.process(&l, &r, 1);
            unchangedRack.process(&refL, &refR, 1);
            require(std::abs(l - refL) < 0.01f, "Filter parameter changes must be smoothed");
            for (int i = 0; i < 1500; ++i)
            {
                l = r = static_cast<float>(std::sin(i * 0.3));
                filterRack.process(&l, &r, 1);
                require(std::isfinite(l), "Filter automation output must remain finite");
            }
            set(filters, "rack1_filter_frequency", 1000);
            set(filters, "rack1_filter_q", 1);
            filterRack.prepare(48000);
            for (int i = 0; i < 4000; ++i) { l = r = 0.5f; filterRack.process(&l, &r, 1); }
            set(filters, "rack1_type", 6);
            float previous = l;
            for (int i = 0; i < 3000; ++i)
            {
                l = r = 0.5f;
                filterRack.process(&l, &r, 1);
                require(std::isfinite(l) && std::abs(l - previous) < 0.01f,
                        "Filter type switch must crossfade");
                previous = l;
            }
            require(std::abs(l) < 0.001f, "Filter type switch must reach new output");
            set(filters, "rack1_type", 7);
            l = std::numeric_limits<float>::max();
            r = std::numeric_limits<float>::infinity();
            filterRack.process(&l, &r, 1);
            require(std::isfinite(l) && std::isfinite(r),
                    "Filter crossfade must handle extreme and non-finite input");
            set(filters, "rack1_type", 8);
            set(filters, "rack1_filter_frequency", 4321);
            set(filters, "rack1_filter_q", 3);
            juce::MemoryBlock state;
            filters.getStateInformation(state);
            CORESynthAudioProcessor restored;
            restore(restored, state);
            require(restored.getAPVTS().getRawParameterValue("rack1_type")->load() == 8
                    && std::abs(restored.getAPVTS().getRawParameterValue("rack1_filter_frequency")->load() - 4321) < 0.01f
                    && std::abs(restored.getAPVTS().getRawParameterValue("rack1_filter_q")->load() - 3) < 0.001f,
                    "Filter settings must round-trip");
            auto old = filters.getAPVTS().copyState();
            for (int i = old.getNumChildren(); --i >= 0;)
            {
                auto id = old.getChild(i).getProperty("id").toString();
                if (id.endsWith("_filter_frequency") || id.endsWith("_filter_q"))
                    old.removeChild(i, nullptr);
            }
            juce::MemoryBlock legacy;
            auto xml = old.createXml();
            juce::AudioProcessor::copyXmlToBinary(*xml, legacy);
            restore(restored, legacy);
            require(std::abs(restored.getAPVTS().getRawParameterValue("rack1_filter_frequency")->load() - 1000) < 0.01f
                    && std::abs(restored.getAPVTS().getRawParameterValue("rack1_filter_q")->load() - 0.70710678f) < 0.001f,
                    "Old states must default new filter parameters");
            filters.loadFactoryPreset(0);
            require(std::abs(filters.getAPVTS().getRawParameterValue("rack1_filter_frequency")->load() - 1000) < 0.01f
                    && std::abs(filters.getAPVTS().getRawParameterValue("rack1_filter_q")->load() - 0.70710678f) < 0.001f,
                    "Presets must reset filter parameters");
        }
        {
            CORESynthAudioProcessor utility;
            set(utility, "rack_enabled", 1);
            set(utility, "rack1_enabled", 1);
            set(utility, "rack1_type", 3);
            set(utility, "rack1_gain_db", 6);
            set(utility, "rack2_type", 4);
            set(utility, "rack2_enabled", 1);
            set(utility, "rack2_dc_cutoff", 20);
            coresynth::effects::EffectsRackIntegration utilRack(utility.getAPVTS());
            utilRack.prepare(48000);
            float l = 0.25f, r = -0.5f;
            utilRack.process(&l, &r, 1);
            require(std::abs(l - 0.25 * std::pow(10.0, 0.3)) < 1e-5 && r < -0.99f,
                    "Gain and DC modules must process in the rack");
            set(utility, "rack2_enabled", 0);
            utilRack.prepare(48000);
            set(utility, "rack1_gain_db", 0);
            l = 0.25f; r = -0.5f;
            utilRack.process(&l, &r, 1);
            require(l > 0.48f, "Gain automation must be smoothed");
            set(utility, "rack1_gain_db", 7);
            juce::MemoryBlock utilityState;
            utility.getStateInformation(utilityState);
            CORESynthAudioProcessor utilityRestored;
            restore(utilityRestored, utilityState);
            require(std::abs(utilityRestored.getAPVTS().getRawParameterValue("rack1_type")->load() - 3) < 0.001f
                    && std::abs(utilityRestored.getAPVTS().getRawParameterValue("rack2_type")->load() - 4) < 0.001f
                    && std::abs(utilityRestored.getAPVTS().getRawParameterValue("rack1_gain_db")->load() - 7) < 0.001f
                    && std::abs(utilityRestored.getAPVTS().getRawParameterValue("rack2_dc_cutoff")->load() - 20) < 0.001f,
                    "Utility rack settings must round-trip");
            auto old = utility.getAPVTS().copyState();
            for (int i = old.getNumChildren(); --i >= 0;)
            {
                const auto id = old.getChild(i).getProperty("id").toString();
                if (id.endsWith("_gain_db") || id.endsWith("_dc_cutoff"))
                    old.removeChild(i, nullptr);
            }
            auto oldUtilityXml = old.createXml();
            juce::MemoryBlock oldUtilityState;
            juce::AudioProcessor::copyXmlToBinary(*oldUtilityXml, oldUtilityState);
            set(utilityRestored, "rack1_gain_db", 12);
            restore(utilityRestored, oldUtilityState);
            require(std::abs(utilityRestored.getAPVTS().getRawParameterValue("rack1_gain_db")->load()) < 0.001f
                    && std::abs(utilityRestored.getAPVTS().getRawParameterValue("rack2_dc_cutoff")->load() - 10) < 0.001f,
                    "Older rack states must default new utility parameters");
            utility.loadFactoryPreset(0);
            require(std::abs(utility.getAPVTS().getRawParameterValue("rack1_gain_db")->load()) < 0.001f
                    && std::abs(utility.getAPVTS().getRawParameterValue("rack2_dc_cutoff")->load() - 10) < 0.001f,
                    "Factory presets must reset utility controls");
        }
        set(synth, "rack_enabled", 1);
        set(synth, "rack1_type", 2);
        set(synth, "rack1_enabled", 1);
        set(synth, "rack1_time", 2);
        set(synth, "rack1_feedback", 0.5f);
        set(synth, "rack1_mix", 1);
        require(synth.getTailLengthSeconds() > 10.0,
                "Enabled delay must extend the reported host tail");
        coresynth::effects::EffectsRackIntegration rack(params);
        rack.prepare(1000);
        std::array<float, 7> left { 1 }, right { -0.5f };
        rack.process(left.data(), right.data(), 3);
        rack.process(left.data() + 3, right.data() + 3, 4);
        require(std::abs(left[2] - 1.0f) < 0.0001f && std::abs(left[4] - 0.5f) < 0.0001f
                && std::abs(right[2] + 0.5f) < 0.0001f, "Plugin rack delay must produce stereo tails");

        rack.prepare(std::numeric_limits<double>::infinity());
        require(rack.hasPreparationError(), "Invalid rack preparation must report an error");
        float errorLeft = 0.25f, errorRight = -0.5f;
        rack.process(&errorLeft, &errorRight, 1);
        require(std::abs(errorLeft - 0.25f) < 0.000001f && std::abs(errorRight + 0.5f) < 0.000001f,
                "Failed rack preparation must bypass processing");
        rack.prepare(1000);
        require(!rack.hasPreparationError(), "Successful reprepare must clear rack error");
        errorLeft = 1; errorRight = 0;
        rack.process(&errorLeft, &errorRight, 1);
        errorLeft = errorRight = 0;
        rack.process(&errorLeft, &errorRight, 1);
        rack.process(&errorLeft, &errorRight, 1);
        require(std::abs(errorLeft - 1.0f) < 0.0001f, "Rack must recover after valid preparation");

        const auto checkBypassTail = [](bool globalBypass)
        {
            CORESynthAudioProcessor instrument;
            set(instrument, "rack_enabled", 1);
            set(instrument, "rack1_type", 2);
            set(instrument, "rack1_enabled", 1);
            set(instrument, "rack1_time", 50);
            set(instrument, "rack1_feedback", 0.5f);
            coresynth::effects::EffectsRackIntegration delayRack(instrument.getAPVTS());
            delayRack.prepare(1000);
            const auto tick = [&delayRack](float input)
            {
                float l = input, r = -input * 0.5f;
                delayRack.process(&l, &r, 1);
                return std::array<float, 2> { l, r };
            };
            tick(1.0f);
            const auto* bypassId = globalBypass ? "rack_enabled" : "rack1_enabled";
            set(instrument, bypassId, 0);
            for (int i = 1; i <= 25; ++i)
                tick(0);
            tick(1.0f); // This impulse arrives after the bypass fade-out.
            for (int i = 27; i <= 60; ++i)
                tick(0);
            set(instrument, bypassId, 1);
            for (int i = 61; i <= 110; ++i)
            {
                const auto output = tick(0);
                if (i == 76)
                    require(std::abs(output[0]) < 0.0001f && std::abs(output[1]) < 0.0001f,
                            "Bypassed input must not enter the delay");
                if (i == 100)
                    require(std::abs(output[0] - 0.5f) < 0.0001f
                            && std::abs(output[1] + 0.25f) < 0.0001f,
                            "Existing delay tail must decay while bypassed");
            }
        };
        checkBypassTail(false);
        checkBypassTail(true);

        const auto checkEnableRamp = [](bool globalBypass)
        {
            CORESynthAudioProcessor instrument;
            set(instrument, "rack_enabled", globalBypass ? 0.0f : 1.0f);
            set(instrument, "rack1_type", 1);
            set(instrument, "rack1_enabled", globalBypass ? 1.0f : 0.0f);
            set(instrument, "rack1_drive", 4);
            coresynth::effects::EffectsRackIntegration transition(instrument.getAPVTS());
            transition.prepare(1000);
            set(instrument, globalBypass ? "rack_enabled" : "rack1_enabled", 1);
            float previous = 0.25f;
            for (int i = 0; i < 25; ++i)
            {
                float l = 0.25f, r = -0.25f;
                transition.process(&l, &r, 1);
                require(l >= previous - 0.00001f && l - previous < 0.04f,
                        "Re-enabling rack or slot must fade in smoothly");
                previous = l;
            }
            require(std::abs(previous - std::tanh(1.0f)) < 0.0001f,
                    "Re-enabled rack or slot must reach its wet output");
        };
        checkEnableRamp(false);
        checkEnableRamp(true);

        {
            CORESynthAudioProcessor instrument;
            set(instrument, "rack_enabled", 1);
            set(instrument, "rack1_type", 2);
            set(instrument, "rack1_enabled", 1);
            set(instrument, "rack1_time", 50);
            set(instrument, "rack1_feedback", 0);
            set(instrument, "rack1_mix", 0);
            coresynth::effects::EffectsRackIntegration delayRack(instrument.getAPVTS());
            delayRack.prepare(1000);
            float l = 1, r = 0;
            delayRack.process(&l, &r, 1);
            for (int i = 1; i < 26; ++i)
            {
                l = r = 0;
                delayRack.process(&l, &r, 1);
            }
            set(instrument, "rack1_mix", 1);
            for (int i = 26; i <= 50; ++i)
            {
                l = r = 0;
                delayRack.process(&l, &r, 1);
            }
            require(std::abs(l - 1.0f) < 0.0001f, "Zero wet must still feed an enabled delay");
        }

        set(synth, "rack_enabled", 0);
        left.fill(0.25f); right.fill(-0.25f);
        for (int i = 0; i < 10; ++i)
            rack.process(left.data(), right.data(), 7);
        left.fill(0.25f); right.fill(-0.25f);
        rack.process(left.data(), right.data(), 7);
        for (std::size_t i = 0; i < left.size(); ++i)
            require(std::abs(left[i] - 0.25f) < 0.000001f && std::abs(right[i] + 0.25f) < 0.000001f,
                    "Rack bypass must preserve dry samples");

        set(synth, "rack_enabled", 1);
        set(synth, "rack1_type", 1);
        set(synth, "rack1_drive", 4);
        rack.prepare(1000);
        left.fill(0.25f); right.fill(-0.25f);
        rack.process(left.data(), right.data(), 7);
        require(std::abs(left[0] - std::tanh(1.0f)) < 0.0001f, "Saturator must process audio");
        set(synth, "rack1_enabled", 0);
        left.fill(0.25f); right.fill(-0.25f);
        rack.process(left.data(), right.data(), 7);
        require(left[0] > left[6] && left[6] > 0.25f,
                "Slot bypass must ramp rather than switch abruptly");

        set(synth, "rack1_enabled", 1);
        rack.prepare(1000);
        set(synth, "rack1_type", 2);
        set(synth, "rack1_time", 1);
        std::array<float, 80> transitionLeft, transitionRight;
        transitionLeft.fill(0.25f);
        transitionRight.fill(0.25f);
        rack.process(transitionLeft.data(), transitionRight.data(), static_cast<int>(transitionLeft.size()));
        require(transitionLeft.front() > 0.7f && transitionLeft.back() < 0.6f,
                "Changing effect type must transition to the new effect");
        for (std::size_t i = 1; i < transitionLeft.size(); ++i)
            require(std::abs(transitionLeft[i] - transitionLeft[i - 1]) < 0.1f,
                    "Effect type change must not switch abruptly");
        set(synth, "rack1_type", 1);
        set(synth, "rack1_bias", 0.6f);
        set(synth, "rack2_type", 1);
        set(synth, "rack2_enabled", 1);
        set(synth, "rack2_drive", 1.5f);
        set(synth, "rack2_bias", -0.5f);
        rack.prepare(1000);
        left[0] = 0.2f; right[0] = 0;
        rack.process(left.data(), right.data(), 1);
        const auto forward = left[0];
        set(synth, "rack1_position", 7);
        rack.prepare(1000);
        left[0] = 0.2f; right[0] = 0;
        rack.process(left.data(), right.data(), 1);
        require(std::abs(left[0] - forward) > 0.01f, "Slot ordering must change serial processing");

        set(synth, "rack1_type", 2);
        set(synth, "rack1_position", 7);
        set(synth, "fx_drive", 0.63f);
        juce::MemoryBlock rackState;
        synth.getStateInformation(rackState);
        CORESynthAudioProcessor restoredRack;
        restore(restoredRack, rackState);
        require(std::abs(params.getRawParameterValue("rack1_type")->load()
                         - restoredRack.getAPVTS().getRawParameterValue("rack1_type")->load()) < 0.001f
                && std::abs(restoredRack.getAPVTS().getRawParameterValue("rack1_position")->load() - 7) < 0.001f,
                "Rack settings must round-trip");
        auto old = params.copyState();
        for (int i = old.getNumChildren(); --i >= 0;)
            if (old.getChild(i).getProperty("id").toString().startsWith("rack"))
                old.removeChild(i, nullptr);
        juce::MemoryBlock oldRackData;
        auto oldRackXml = old.createXml();
        juce::AudioProcessor::copyXmlToBinary(*oldRackXml, oldRackData);
        restore(restoredRack, oldRackData);
        require(restoredRack.getAPVTS().getRawParameterValue("rack_enabled")->load() < 0.5f
                && restoredRack.getAPVTS().getRawParameterValue("rack1_type")->load() < 0.5f
                && std::abs(restoredRack.getAPVTS().getRawParameterValue("fx_drive")->load() - 0.63f) < 0.001f,
                "Old state must bypass/reset rack and retain legacy effects");
        synth.loadFactoryPreset(0);
        require(params.getRawParameterValue("rack_enabled")->load() < 0.5f
                && params.getRawParameterValue("rack1_type")->load() < 0.5f,
                "Factory presets must reset rack");

        CORESynthAudioProcessor dry, wet;
        init(dry, 48000); init(wet, 48000);
        set(wet, "rack_enabled", 1);
        set(wet, "rack1_type", 1);
        set(wet, "rack1_enabled", 1);
        set(wet, "rack1_drive", 8);
        const auto a = render(dry, 4800, 60, 1.0f);
        const auto b = render(wet, 4800, 60, 1.0f);
        double difference = 0;
        for (int i = 2000; i < 4800; ++i)
            difference += std::abs(a.getSample(0, i) - b.getSample(0, i));
        require(difference > 10, "Rack must affect actual plugin render");
        CORESynthAudioProcessor filterWet;
        init(filterWet, 48000);
        set(filterWet, "rack_enabled", 1);
        set(filterWet, "rack1_type", 5);
        set(filterWet, "rack1_enabled", 1);
        set(filterWet, "rack1_filter_frequency", 100);
        const auto filtered = render(filterWet, 4800, 60, 1.0f);
        difference = 0;
        for (int i = 2000; i < 4800; ++i)
            difference += std::abs(a.getSample(0, i) - filtered.getSample(0, i));
        require(difference > 1, "Rack filter must affect actual plugin render");

        CORESynthAudioProcessor baseline, bypassed;
        init(baseline, 48000); init(bypassed, 48000);
        for (auto* instrument : { &baseline, &bypassed })
        {
            set(*instrument, "fx_drive", 0.6f);
            set(*instrument, "fx_drive_mix", 0.4f);
            set(*instrument, "fx_delay_mix", 0.3f);
            set(*instrument, "fx_reverb_mix", 0.2f);
        }
        set(bypassed, "rack1_type", 1);
        set(bypassed, "rack1_enabled", 1);
        set(bypassed, "rack1_drive", 10);
        set(bypassed, "rack_input", 3);
        const auto oldAudio = render(baseline, 4800, 60, 1.0f);
        const auto bypassAudio = render(bypassed, 4800, 60, 1.0f);
        for (int channel = 0; channel < 2; ++channel)
            require(std::memcmp(oldAudio.getReadPointer(channel), bypassAudio.getReadPointer(channel),
                                4800 * sizeof(float)) == 0,
                    "Disabled rack must leave legacy FX audio bit-identical");
    };
    testRackIntegration();

    for (int oscillator = 1; oscillator <= 3; ++oscillator)
    {
        for (int engine = 0; engine < 4; ++engine)
        {
            CORESynthAudioProcessor legacy, disabled, table;
            for (auto* synth : { &legacy, &disabled, &table })
            {
                init(*synth, 48000.0);
                set(*synth, "osc1_level", 0.0f);
                const auto prefix = "osc" + juce::String(oscillator);
                set(*synth, (prefix + "_level").toRawUTF8(), 1.0f);
                set(*synth, (prefix + "_engine").toRawUTF8(), static_cast<float>(engine));
                set(*synth, "sustain", 1.0f);
            }
            set(disabled, positionIds[oscillator - 1], 1.0f);
            set(table, enableIds[oscillator - 1], 1.0f);
            set(table, positionIds[oscillator - 1], 1.0f);
            const auto a = render(legacy, 6000, 69, 1.0f);
            const auto b = render(disabled, 6000, 69, 1.0f);
            const auto c = render(table, 6000, 69, 1.0f);
            double difference = 0.0;
            for (int i = 0; i < 6000; ++i)
            {
                require(a.getSample(0, i) == b.getSample(0, i),
                        "Disabled wavetable must preserve legacy audio exactly");
                difference += std::abs(a.getSample(0, i) - c.getSample(0, i));
            }
            require(rms(c, 3000, 6000) > 0.01f && difference > 5.0,
                    "Wavetable override must produce audible non-legacy audio for every engine");
        }
    }

    {
        CORESynthAudioProcessor legacy, changed;
        for (auto* synth : { &legacy, &changed })
        {
            init(*synth, 48000.0);
            set(*synth, "osc1_level", 0.0f);
            set(*synth, "osc4_level", 1.0f);
            set(*synth, "osc4_engine", 3.0f);
        }
        for (int i = 0; i < 3; ++i)
        {
            set(changed, enableIds[i], 1.0f);
            set(changed, positionIds[i], 1.0f);
        }
        const auto a = render(legacy, 6000, 69, 1.0f);
        const auto b = render(changed, 6000, 69, 1.0f);
        for (int i = 0; i < 6000; ++i)
            require(a.getSample(0, i) == b.getSample(0, i),
                    "The fourth oscillator must remain unaffected by wavetable overrides");
    }

    for (const double rate : { 8000.0, 11025.0, 44100.0, 48000.0, 96000.0 })
    {
        CORESynthAudioProcessor sine, saw;
        for (auto* synth : { &sine, &saw })
        {
            init(*synth, rate);
            set(*synth, "osc1_wavetable", 1.0f);
            set(*synth, "sustain", 1.0f);
        }
        set(saw, "osc1_wt_position", 1.0f);
        const auto a = render(sine, 12000, 69, 1.0f);
        const auto b = render(saw, 12000, 69, 1.0f);
        require(rms(a, 3000, 12000) > 0.01f && rms(b, 3000, 12000) > 0.01f,
                "Wavetable audio must stay finite and audible at supported rates");
        double diff = 0.0;
        for (int i = 3000; i < 12000; ++i)
            diff += std::abs(a.getSample(0, i) - b.getSample(0, i));
        require(diff > 5.0, "Frame position must change the waveform");
        // The fundamental of both frames is identical, so their phase and pitch
        // can be compared independently of the saw frame's extra zero crossings.
        double sinA = 0.0, cosA = 0.0, sinB = 0.0, cosB = 0.0;
        for (int i = 3000; i < 12000; ++i)
        {
            const auto angle = juce::MathConstants<double>::twoPi * 440.0 * i / rate;
            sinA += a.getSample(0, i) * std::sin(angle);
            cosA += a.getSample(0, i) * std::cos(angle);
            sinB += b.getSample(0, i) * std::sin(angle);
            cosB += b.getSample(0, i) * std::cos(angle);
        }
        require(std::abs(std::atan2(cosA, sinA) - std::atan2(cosB, sinB)) < 0.02,
                "Frame position must not change fundamental pitch or phase");
    }

    {
        CORESynthAudioProcessor synth;
        init(synth, 48000.0);
        set(synth, "sustain", 1.0f);
        set(synth, "osc1_wavetable", 1.0f);
        render(synth, 2400, 69, 1.0f);
        set(synth, "osc1_wt_position", 1.0f);
        juce::AudioBuffer<float> audio(2, 1440);
        juce::MidiBuffer midi;
        synth.processBlock(audio, midi);
        float phase = 0.0f;
        constexpr float increment = 440.0f / 48000.0f;
        for (int i = 0; i < 3840; ++i)
        {
            phase += increment;
            if (phase >= 1.0f)
                phase -= 1.0f;
            if (i >= 2400)
            {
                // The next STFT frame begins at source sample 2560
                // after the parameter change at the previous block boundary.
                const auto position = i < 2560 ? 0.0f
                    : std::min(1.0f, static_cast<float>(i - 2559) / 960.0f);
                const auto expected = synth.getWavetableBank().sample(phase, position, increment)
                                    * 0.25f * std::sqrt(0.5f);
                require(std::abs(audio.getSample(0, i - 2400) - expected) < 0.00002f,
                        "Held-note position changes must use the shared bank, preserve phase and smooth over 20 ms");
            }
        }

        {
            CORESynthAudioProcessor synth;
            init(synth, 48000.0);
            set(synth, "osc1_wavetable", 1.0f);
            set(synth, "osc1_level", 0.0f);
            set(synth, "osc1_pan", 1.0f);
            set(synth, "osc1_detune", 12.0f);
            set(synth, "sustain", 1.0f);
            set(synth, "mod_route1_source", static_cast<float>(coresynth::modulation::Source::velocity));
            set(synth, "mod_route1_destination", static_cast<float>(coresynth::modulation::Destination::osc1Level));
            set(synth, "mod_route1_depth", 1.0f);
            const auto audio = render(synth, 9600, 69, 1.0f);
            require(channelRms(audio, 0, 3000, 9600) < 0.000001f
                    && channelRms(audio, 1, 3000, 9600) > 0.01f,
                    "Wavetable must honor oscillator pan and level modulation");
            int crossings = 0;
            for (int i = 4801; i < 9600; ++i)
                if (audio.getSample(1, i - 1) <= 0.0f && audio.getSample(1, i) > 0.0f)
                    ++crossings;
            require(crossings >= 87 && crossings <= 89,
                    "Wavetable must honor oscillator detune");
        }
    }
}

void testEnvelope()
{
    CORESynthAudioProcessor synth;
    init(synth, 48000.0);
    auto buffer = render(synth, 14400, 69, 1.0f, 5760);
    const auto peak = rms(buffer, 700, 1100);
    const auto sustain = rms(buffer, 3000, 5000);
    require(peak > sustain * 2.0f && peak < sustain * 5.0f,
            "ADSR must decay from peak to sustain");
    require(rms(buffer, 7000, 8500) < sustain * 0.8f,
            "ADSR must release after note-off");
    require(rms(buffer, 11000, 14400) < 0.000001f,
            "Release must finish and silence the voice");
}

void testFilterAndVelocity()
{
    CORESynthAudioProcessor bypass, filtered;
    init(bypass, 48000.0);
    init(filtered, 48000.0);
    set(filtered, "filter1_type", 0.0f);
    set(filtered, "cutoff1", 200.0f);
    const auto open = render(bypass, 4800, 93, 1.0f);
    const auto closed = render(filtered, 4800, 93, 1.0f);
    require(rms(closed, 3000, 4800) < rms(open, 3000, 4800) * 0.25f,
            "Low-pass filter must attenuate high notes");

    CORESynthAudioProcessor soft, loud;
    init(soft, 48000.0);
    init(loud, 48000.0);
    set(soft, "mx_vel_level", 1.0f);
    set(loud, "mx_vel_level", 1.0f);
    auto quiet = render(soft, 4800, 69, 0.25f);
    auto strong = render(loud, 4800, 69, 1.0f);
    require(rms(quiet, 3000, 4800) < rms(strong, 3000, 4800) * 0.35f,
            "Velocity-to-level must respond to note velocity");

    CORESynthAudioProcessor dark, bright;
    init(dark, 48000.0);
    init(bright, 48000.0);
    for (auto* synth : { &dark, &bright })
    {
        set(*synth, "filter1_type", 0.0f);
        set(*synth, "cutoff1", 500.0f);
        set(*synth, "mx_vel_cutoff", 1.0f);
    }
    auto darkNote = render(dark, 4800, 93, 0.2f);
    auto brightNote = render(bright, 4800, 93, 1.0f);
    require(rms(brightNote, 3000, 4800) > rms(darkNote, 3000, 4800) * 2.0f,
            "Velocity-to-cutoff must respond to note velocity");
}

void testPitchWheel()
{
    CORESynthAudioProcessor synth;
    init(synth, 48000.0);
    juce::AudioBuffer<float> buffer(2, 16000);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 69, 1.0f), 0);
    midi.addEvent(juce::MidiMessage::pitchWheel(1, 16383), 6400);
    synth.processBlock(buffer, midi);
    const auto latency = synth.getLatencySamples();
    const auto crossings = [&buffer](int start, int end)
    {
        int count = 0;
        for (int i = start + 1; i < end; ++i)
            if (buffer.getSample(0, i - 1) <= 0.0f && buffer.getSample(0, i) > 0.0f)
                ++count;
        return count;
    };
    require(crossings(9000 + latency, 13800 + latency)
            > crossings(1000 + latency, 5800 + latency) + 2,
            "Pitch wheel must change pitch during a held note");
}

void testSawAntialiasing()
{
    constexpr double rate = 48000.0;
    constexpr int note = 127;
    CORESynthAudioProcessor synth;
    init(synth, rate);
    set(synth, "osc1_type", 1.0f);
    set(synth, "sustain", 1.0f);
    const auto buffer = render(synth, 20000, note, 1.0f);
    const double frequency = juce::MidiMessage::getMidiNoteInHertz(note);
    const double aliasFrequency = rate - 2.0 * frequency;
    double real = 0.0, imag = 0.0, fundamentalReal = 0.0, fundamentalImag = 0.0;
    double naiveReal = 0.0, naiveImag = 0.0, naiveFundReal = 0.0, naiveFundImag = 0.0;
    for (int i = 4000; i < 20000; ++i)
    {
        const auto angle = juce::MathConstants<double>::twoPi * aliasFrequency * i / rate;
        const auto fundAngle = juce::MathConstants<double>::twoPi * frequency * i / rate;
        const double value = buffer.getSample(0, i);
        const double phase = std::fmod(frequency * (i + 1) / rate, 1.0);
        const double naive = 2.0 * phase - 1.0;
        real += value * std::cos(angle);
        imag += value * std::sin(angle);
        fundamentalReal += value * std::cos(fundAngle);
        fundamentalImag += value * std::sin(fundAngle);
        naiveReal += naive * std::cos(angle);
        naiveImag += naive * std::sin(angle);
        naiveFundReal += naive * std::cos(fundAngle);
        naiveFundImag += naive * std::sin(fundAngle);
    }
    const auto aliasRatio = std::hypot(real, imag) / std::hypot(fundamentalReal, fundamentalImag);
    const auto naiveRatio = std::hypot(naiveReal, naiveImag) / std::hypot(naiveFundReal, naiveFundImag);
    require(aliasRatio < naiveRatio * 0.6, "PolyBLEP saw must reduce the measured alias");
}

float positiveFraction(const juce::AudioBuffer<float>& buffer, int start, int end)
{
    int positiveSamples = 0;
    for (int i = start; i < end; ++i)
        positiveSamples += buffer.getSample(0, i) > 0.0f ? 1 : 0;
    return static_cast<float>(positiveSamples) / static_cast<float>(end - start);
}

void testPulseWidth()
{
    CORESynthAudioProcessor narrow, wide;
    init(narrow, 48000.0);
    init(wide, 48000.0);
    for (auto* synth : { &narrow, &wide })
    {
        set(*synth, "osc1_type", 2.0f);
        set(*synth, "sustain", 1.0f);
    }
    set(narrow, "osc1_pulse_width", 0.25f);
    set(wide, "osc1_pulse_width", 0.75f);
    const auto narrowWave = render(narrow, 20000, 69, 1.0f);
    const auto wideWave = render(wide, 20000, 69, 1.0f);
    const auto narrowDuty = positiveFraction(narrowWave, 6000, 18000);
    const auto wideDuty = positiveFraction(wideWave, 6000, 18000);
    require(std::abs(narrowDuty - 0.25f) < 0.04f,
            "Pulse width must set the square wave's positive duty cycle");
    require(std::abs(wideDuty - 0.75f) < 0.04f,
            "Pulse width must support asymmetric square waves");
}

void testHaloModulator()
{
    using namespace coresynth::modulation;
    require(haloQuantise(3.4f, 0) == 3.4f && haloQuantise(3.4f, 1) == 3.0f
                && haloQuantise(4.0f, 3) == 3.0f && haloQuantise(13.0f, 2) == 12.0f
                && haloQuantise(6.0f, 4) == 5.0f,
            "HALO quantiser must snap to the selected scale");

    HaloSequencer::Settings settings;
    settings.range = 0;
    settings.stages = 3;
    settings.loopStage = 2;
    for (int i = 0; i < haloStageCount; ++i)
    {
        settings.times[static_cast<std::size_t>(i)] = 0.0f;
        settings.levels[static_cast<std::size_t>(i)] = static_cast<float>(i) * 0.25f;
    }
    HaloSequencer sequencer;
    sequencer.noteOn(settings);
    std::array<int, haloStageCount> visits {};
    for (int i = 0; i < 4800; ++i)
    {
        const auto value = sequencer.process(settings, 48000.0);
        ++visits[static_cast<std::size_t>(sequencer.getStage())];
        require(std::abs(value - settings.levels[static_cast<std::size_t>(sequencer.getStage())]) < 1.0e-6f,
                "Unslewed HALO output must equal the current stage level");
    }
    require(visits[0] > 0 && visits[0] < 600 && visits[1] > 1500 && visits[2] > 1500 && visits[3] == 0,
            "HALO loop must play stage 1 once, then cycle from the LOOP stage within STAGES");

    settings.direction = 1;
    settings.loopStage = 1;
    sequencer.noteOn(settings);
    require(sequencer.getStage() == 2, "HALO reverse mode must begin at the final active stage");
    for (int i = 0; i < 500; ++i)
        sequencer.process(settings, 48000.0);
    require(sequencer.getStage() == 1, "HALO reverse mode must count down through stages");

    settings.direction = 2;
    settings.mode = 0;
    sequencer.noteOn(settings);
    for (int step = 0; step < 4; ++step)
        for (int i = 0; i < 500; ++i)
            sequencer.process(settings, 48000.0);
    require(sequencer.getStage() == 0, "HALO ping-pong mode must bounce at both ends");

    settings.direction = 0;
    settings.swing = 0.25f;
    require(std::abs(HaloSequencer::stageDurationSeconds(settings, 0) - 0.0125f) < 1.0e-5f
            && std::abs(HaloSequencer::stageDurationSeconds(settings, 1) - 0.0075f) < 1.0e-5f,
            "HALO swing must lengthen alternating steps while preserving the pair duration");

    settings.swing = 0.0f;
    settings.ratchet = 4;
    sequencer.noteOn(settings);
    int ratchetPulses = 0;
    for (int i = 0; i < 500; ++i)
    {
        sequencer.process(settings, 48000.0);
        ratchetPulses += sequencer.stagePulse() ? 1 : 0;
    }
    require(ratchetPulses == 4, "HALO ratchet must emit four pulses in a four-way step");

    settings.ratchet = 1;
    settings.levels[0] = 0.37f;
    settings.probability = 0.0f;
    sequencer.noteOn(settings);
    require(sequencer.getValue() == 0.0f, "HALO zero probability must suppress the step");
    settings.probability = 1.0f;
    sequencer.noteOn(settings);
    require(std::abs(sequencer.getValue() - settings.levels[0]) < 1.0e-6f,
            "HALO full probability must always trigger");

    settings.direction = 0;
    settings.mode = 1;
    sequencer.noteOn(settings);
    for (int i = 0; i < 4800; ++i)
        sequencer.process(settings, 48000.0);
    require(sequencer.getStage() == 2 && sequencer.getValue() == 0.5f,
            "HALO once mode must hold the last stage");

    settings.mode = 0;
    settings.slew = 1.0f;
    settings.levels[0] = 0.0f;
    settings.levels[1] = 1.0f;
    sequencer.noteOn(settings);
    bool between = false;
    for (int i = 0; i < 960; ++i)
    {
        const auto value = sequencer.process(settings, 48000.0);
        between = between || (sequencer.getStage() == 1 && value > 0.1f && value < 0.9f);
    }
    require(between, "HALO slew must glide between stage levels");

    const auto zeroCrossings = [](const juce::AudioBuffer<float>& audio, int start, int end)
    {
        int count = 0;
        for (int i = start + 1; i < end; ++i)
            if ((audio.getSample(0, i - 1) < 0.0f) != (audio.getSample(0, i) < 0.0f))
                ++count;
        return count;
    };
    const auto prepare = [](CORESynthAudioProcessor& synth)
    {
        init(synth, 48000.0);
        set(synth, "sustain", 1.0f);
        set(synth, "halo_range", 0.0f);
        for (int i = 0; i < haloStageCount; ++i)
            set(synth, haloLevelId(i).toRawUTF8(), 1.0f);
    };
    CORESynthAudioProcessor dry, pitched, gated, ratcheted;
    prepare(dry);
    prepare(pitched);
    prepare(gated);
    prepare(ratcheted);
    set(ratcheted, "halo_ratchet", 4.0f);
    set(pitched, "halo_pitch", 12.0f);
    set(pitched, "halo_quantise", 0.0f);
    set(gated, "halo_amp", 1.0f);
    for (int i = 0; i < haloStageCount; ++i)
        set(gated, haloLevelId(i).toRawUTF8(), 0.0f);
    const auto dryAudio = render(dry, 9600, 57, 1.0f);
    const auto pitchedAudio = render(pitched, 9600, 57, 1.0f);
    const auto gatedAudio = render(gated, 9600, 57, 1.0f);
    const auto ratchetAudio = render(ratcheted, 9600, 57, 1.0f);
    const auto dryCrossings = zeroCrossings(dryAudio, 2400, 9600);
    const auto pitchedCrossings = zeroCrossings(pitchedAudio, 2400, 9600);
    require(pitchedCrossings > dryCrossings * 18 / 10 && pitchedCrossings < dryCrossings * 22 / 10,
            "HALO PITCH output must transpose the voice by its depth");
    require(rms(dryAudio, 2400, 9600) > 0.01f && rms(gatedAudio, 2400, 9600) < rms(dryAudio, 2400, 9600) * 0.01f,
            "HALO VCA output must close the voice on zero-level stages");
    require(rms(ratchetAudio, 2400, 9600) < rms(dryAudio, 2400, 9600) * 0.9f,
            "HALO ratchet must create audible repeated gate accents");
    require(dry.getHaloDisplayStage() >= 0, "HALO display must report the playing stage");
}

void testAssignableModulationRoute()
{
    CORESynthAudioProcessor dry, modulated;
    init(dry, 48000.0);
    init(modulated, 48000.0);
    set(dry, "sustain", 1.0f);
    set(modulated, "sustain", 1.0f);
    set(modulated, "mod_route1_source", 3.0f);
    set(modulated, "mod_route1_destination", 1.0f);
    set(modulated, "mod_route1_depth", -1.0f);
    const auto dryAudio = render(dry, 8000, 69, 1.0f);
    const auto modulatedAudio = render(modulated, 8000, 69, 1.0f);
    require(rms(modulatedAudio, 3000, 7000) < rms(dryAudio, 3000, 7000) * 0.01f,
            "Velocity modulation route must control oscillator level");

    CORESynthAudioProcessor dryFx, modulatedFx;
    init(dryFx, 48000.0);
    init(modulatedFx, 48000.0);
    set(dryFx, "fx_drive_mix", 1.0f);
    set(modulatedFx, "fx_drive_mix", 1.0f);
    set(modulatedFx, "mod_route1_source", 3.0f);
    set(modulatedFx, "mod_route1_destination",
        static_cast<float>(coresynth::modulation::Destination::drive));
    set(modulatedFx, "mod_route1_depth", 1.0f);
    const auto cleanFx = render(dryFx, 8000, 69, 1.0f);
    const auto drivenFx = render(modulatedFx, 8000, 69, 1.0f);
    double difference = 0.0;
    for (int i = 3000; i < 7000; ++i)
    {
        const auto delta = cleanFx.getSample(0, i) - drivenFx.getSample(0, i);
        difference += delta * delta;
    }
    require(std::sqrt(difference / 4000.0) > 0.05,
            "Velocity modulation route must control the global drive effect");
}

void testModulationSources()
{
    using namespace coresynth::modulation;
    require(std::abs(lfoRateHz(3.0f, false, 0, 140.0) - 3.0f) < 1.0e-6f, "Free LFO must use its rate");
    require(std::abs(lfoRateHz(3.0f, true, defaultLfoSyncIndex, 120.0) - 2.0f) < 1.0e-4f,
            "A synced 1/4 LFO at 120 BPM must run at 2 Hz");
    require(std::abs(lfoRateHz(std::numeric_limits<float>::quiet_NaN(), false, 0, 120.0) - 1.0f) < 1.0e-6f,
            "Non-finite free LFO rate must use a safe fallback");
    require(std::abs(lfoRateHz(-10.0f, false, 0, 120.0) - 0.001f) < 1.0e-6f,
            "Negative free LFO rate must clamp to its safe minimum");
    require(std::abs(lfoRateHz(3.0f, true, 8, std::numeric_limits<double>::quiet_NaN()) - 2.0f) < 1.0e-4f,
            "Non-finite host tempo must use the 120 BPM fallback");
    require(lfoRateHz(3.0f, true, 8, 1.0e9) < 20000.0f,
            "Extreme host tempo must not produce an unbounded LFO rate");

    Lfo lfo;
    lfo.reset(1);
    require(std::abs(lfo.value(LfoShape::sawUp) + 1.0f) < 1.0e-6f
            && std::abs(lfo.value(LfoShape::square) - 1.0f) < 1.0e-6f
            && std::abs(lfo.value(LfoShape::triangle) + 1.0f) < 1.0e-6f,
            "LFO shapes must start at their cycle origin");
    // Use a realistic supported sample rate; 100 Hz is intentionally
    // rejected by Lfo::advance() as invalid host timing.
    for (int i = 0; i < 2500; ++i)
        lfo.advance(1.0f, 10000.0);
    require(std::abs(lfo.value(LfoShape::sine) - 1.0f) < 1.0e-4f
            && std::abs(lfo.value(LfoShape::triangle)) < 1.0e-4f,
            "LFO shapes must follow their phase");
    const auto held = lfo.value(LfoShape::sampleHold);
    for (int i = 0; i < 10000; ++i)
        lfo.advance(1.0f, 10000.0);
    require(std::abs(lfo.value(LfoShape::sampleHold) - held) > 1.0e-6f
            && std::abs(lfo.value(LfoShape::sampleHold)) <= 1.0f,
            "Sample and hold must change value on each cycle");

    // Invalid timing/rate inputs must not corrupt the running LFO phase.
    const auto phaseBeforeInvalidAdvance = lfo.getPhase();
    for (const auto invalidRate : { -1.0f, 0.0f,
                                    std::numeric_limits<float>::infinity(),
                                    std::numeric_limits<float>::quiet_NaN() })
        lfo.advance(invalidRate, 48000.0);
    for (const auto invalidSampleRate : { 0.0, -1.0, 7999.0, 384001.0,
                                          std::numeric_limits<double>::infinity(),
                                          std::numeric_limits<double>::quiet_NaN() })
        lfo.advance(1.0f, invalidSampleRate);
    require(lfo.getPhase() == phaseBeforeInvalidAdvance,
            "Invalid LFO rate or sample rate must leave phase unchanged");
    lfo.advance(1.0e9f, 48000.0);
    require(lfo.getPhase() >= 0.0f && lfo.getPhase() < 1.0f,
            "LFO phase must remain normalized at extreme control rates");

    ModEnvelope envelope;
    const ModEnvelope::Settings settings { 0.01f, 0.01f, 0.4f, 0.01f };
    envelope.noteOn();
    float peak = 0.0f;
    for (int i = 0; i < 1000; ++i)
        peak = juce::jmax(peak, envelope.process(settings, 10000.0));
    require(peak > 0.999f && std::abs(envelope.getValue() - 0.4f) < 1.0e-4f,
            "Mod envelope must reach peak then hold sustain");
    envelope.noteOff();
    for (int i = 0; i < 200; ++i)
        envelope.process(settings, 10000.0);
    require(envelope.getValue() == 0.0f, "Mod envelope must release to zero");

    CORESynthAudioProcessor dry, modulated;
    init(dry, 48000.0);
    init(modulated, 48000.0);
    for (auto* synth : { &dry, &modulated })
        set(*synth, "sustain", 1.0f);
    set(modulated, "menv1_attack", 0.001f);
    set(modulated, "menv1_sustain", 1.0f);
    set(modulated, "mod_route1_extra_source", 3.0f);
    set(modulated, "mod_route1_destination", 1.0f);
    set(modulated, "mod_route1_depth", -1.0f);
    const auto dryAudio = render(dry, 8000, 69, 1.0f);
    const auto modulatedAudio = render(modulated, 8000, 69, 1.0f);
    require(rms(modulatedAudio, 3000, 7000) < rms(dryAudio, 3000, 7000) * 0.01f,
            "Mod envelope route must control oscillator level");
}

int positiveZeroCrossings(const juce::AudioBuffer<float>& buffer, int start, int end)
{
    int crossings = 0;
    for (int i = start + 1; i < end; ++i)
        if (buffer.getSample(0, i - 1) <= 0.0f && buffer.getSample(0, i) > 0.0f)
            ++crossings;
    return crossings;
}

double spectralMagnitude(const juce::AudioBuffer<float>& buffer, double frequency,
                         double sampleRate, int start, int end)
{
    double real = 0.0;
    double imag = 0.0;
    for (int i = start; i < end; ++i)
    {
        const auto angle = juce::MathConstants<double>::twoPi * frequency * i / sampleRate;
        const auto sample = static_cast<double>(buffer.getSample(0, i));
        real += sample * std::cos(angle);
        imag += sample * std::sin(angle);
    }
    return std::hypot(real, imag);
}

void silenceOscillators(CORESynthAudioProcessor& synth)
{
    for (int i = 1; i <= 4; ++i)
        set(synth, ("osc" + juce::String(i) + "_level").toRawUTF8(), 0.0f);
    set(synth, "sustain", 1.0f);
    set(synth, "filter1_type", 3.0f);
    set(synth, "filter2_type", 3.0f);
}

void testSubAndNoiseGenerators()
{
    CORESynthAudioProcessor legacySound, zeroedSound;
    init(legacySound, 48000.0);
    init(zeroedSound, 48000.0);
    const auto legacy = render(legacySound, 8000, 69, 1.0f);
    set(zeroedSound, "sub_level", 0.0f);
    set(zeroedSound, "noise_level", 0.0f);
    const auto unchanged = render(zeroedSound, 8000, 69, 1.0f);
    for (int i = 0; i < legacy.getNumSamples(); ++i)
        require(std::abs(legacy.getSample(0, i) - unchanged.getSample(0, i)) < 0.0000001f
                && std::abs(legacy.getSample(1, i) - unchanged.getSample(1, i)) < 0.0000001f,
                "Zero sub and noise levels must preserve the previous sound exactly");

    CORESynthAudioProcessor subOneOctave, subTwoOctaves, sine, square, quietSub;
    for (auto* synth : { &subOneOctave, &subTwoOctaves, &sine, &square, &quietSub })
    {
        init(*synth, 48000.0);
        silenceOscillators(*synth);
        set(*synth, "sub_level", 1.0f);
    }
    set(subTwoOctaves, "sub_octave", 1.0f);
    set(square, "sub_wave", 1.0f);
    set(quietSub, "sub_level", 0.25f);
    const auto oneOctaveAudio = render(subOneOctave, 24000, 69, 1.0f);
    const auto twoOctaveAudio = render(subTwoOctaves, 24000, 69, 1.0f);
    const auto sineAudio = render(sine, 24000, 69, 1.0f);
    const auto squareAudio = render(square, 24000, 69, 1.0f);
    const auto quietAudio = render(quietSub, 24000, 69, 1.0f);
    const auto oneOctaveCrossings = positiveZeroCrossings(oneOctaveAudio, 7000, 22000);
    const auto twoOctaveCrossings = positiveZeroCrossings(twoOctaveAudio, 7000, 22000);
    require(oneOctaveCrossings > twoOctaveCrossings * 1.8
            && oneOctaveCrossings < twoOctaveCrossings * 2.2,
            "Sub octave choices must track the played pitch at -1 and -2 octaves");
    const auto sineFundamental = spectralMagnitude(sineAudio, 220.0, 48000.0, 7200, 21600);
    const auto sineThirdHarmonic = spectralMagnitude(sineAudio, 660.0, 48000.0, 7200, 21600);
    const auto squareFundamental = spectralMagnitude(squareAudio, 220.0, 48000.0, 7200, 21600);
    const auto squareThirdHarmonic = spectralMagnitude(squareAudio, 660.0, 48000.0, 7200, 21600);
    require(sineThirdHarmonic < sineFundamental * 0.1
            && squareThirdHarmonic > squareFundamental * 0.2,
            "Sub sine and square selections must have distinct harmonic spectra");
    CORESynthAudioProcessor highSquare;
    init(highSquare, 48000.0);
    silenceOscillators(highSquare);
    set(highSquare, "sub_level", 1.0f);
    set(highSquare, "sub_wave", 1.0f);
    const auto highSquareAudio = render(highSquare, 24000, 127, 1.0f);
    const double highSubFrequency = juce::MidiMessage::getMidiNoteInHertz(127) * 0.5;
    const double aliasFrequency = std::abs(48000.0 - 5.0 * highSubFrequency);
    double naiveAliasReal = 0.0;
    double naiveAliasImag = 0.0;
    double naiveFundamentalReal = 0.0;
    double naiveFundamentalImag = 0.0;
    for (int i = 7200; i < 21600; ++i)
    {
        const auto phase = std::fmod(highSubFrequency * (i + 1) / 48000.0, 1.0);
        const auto naive = phase < 0.5 ? 1.0 : -1.0;
        const auto aliasAngle = juce::MathConstants<double>::twoPi * aliasFrequency * i / 48000.0;
        const auto fundamentalAngle = juce::MathConstants<double>::twoPi * highSubFrequency * i / 48000.0;
        naiveAliasReal += naive * std::cos(aliasAngle);
        naiveAliasImag += naive * std::sin(aliasAngle);
        naiveFundamentalReal += naive * std::cos(fundamentalAngle);
        naiveFundamentalImag += naive * std::sin(fundamentalAngle);
    }
    const auto aliasRatio = spectralMagnitude(highSquareAudio, aliasFrequency, 48000.0, 7200, 21600)
                          / spectralMagnitude(highSquareAudio, highSubFrequency, 48000.0, 7200, 21600);
    const auto naiveAliasRatio = std::hypot(naiveAliasReal, naiveAliasImag)
                               / std::hypot(naiveFundamentalReal, naiveFundamentalImag);
    require(aliasRatio < naiveAliasRatio * 0.6,
            "Sub square antialiasing must reduce high-note alias energy");
    require(std::abs(rms(quietAudio, 7000, 22000) * 4.0f
                     - rms(oneOctaveAudio, 7000, 22000)) < 0.001f,
            "Sub level must scale the per-voice generator");

    CORESynthAudioProcessor noise;
    init(noise, 48000.0);
    silenceOscillators(noise);
    set(noise, "noise_level", 1.0f);
    const auto emptySampler = render(noise, 4800, 69, 1.0f);
    require(rms(emptySampler, 0, 4800) < 0.000001f, "Sampler without a sample must stay silent");
    TemporaryWav samplerWav;
    loadSamplerFixture(noise, samplerWav);
    const auto noiseAudio = render(noise, 24000, 60, 1.0f);
    require(channelRms(noiseAudio, 0, 7000, 22000) > 0.005f
            && channelRms(noiseAudio, 1, 7000, 22000) > 0.005f,
            "Sampler must produce audible stereo output");
    float noisePeak = 0.0f;
    for (int channel = 0; channel < noiseAudio.getNumChannels(); ++channel)
        for (int i = 0; i < noiseAudio.getNumSamples(); ++i)
        {
            require(std::isfinite(noiseAudio.getSample(channel, i)),
                    "Sub and sampler generators must produce finite output");
            noisePeak = juce::jmax(noisePeak, std::abs(noiseAudio.getSample(channel, i)));
        }
    require(noisePeak <= 0.5f,
            "Per-voice sampler output must remain bounded");

    const auto samplerPitch = [&](float tune, float root)
    {
        CORESynthAudioProcessor synth;
        init(synth, 48000.0);
        silenceOscillators(synth);
        set(synth, "sustain", 1.0f);
        set(synth, "noise_level", 1.0f);
        loadSamplerFixture(synth, samplerWav);
        set(synth, "sampler_tune", tune);
        set(synth, "sampler_root", root);
        const auto audio = render(synth, 24000, 60, 1.0f);
        int crossings = 0;
        for (int i = 4001; i < 24000; ++i)
            if (audio.getSample(0, i - 1) <= 0.0f && audio.getSample(0, i) > 0.0f)
                ++crossings;
        return crossings;
    };
    const auto rootPitch = samplerPitch(0.0f, 60.0f);
    require(std::abs(rootPitch - 83) <= 2, "Sampler must play the sample at its root note pitch");
    require(std::abs(samplerPitch(12.0f, 60.0f) - rootPitch * 2) <= 3,
            "Sampler tune must transpose the sample");
    require(std::abs(samplerPitch(0.0f, 48.0f) - rootPitch * 2) <= 3,
            "Sampler root note must set the untransposed key");
}

void testSubAndNoiseModulation()
{
    require(static_cast<int>(coresynth::modulation::Destination::reverbMix) == 29
            && coresynth::modulation::destinationNames().size() == 30
            && coresynth::modulation::destinationParameterIds.size() == 30,
            "Legacy modulation destination indices, names and IDs must remain unchanged");
    CORESynthAudioProcessor compatibility;
    auto* legacyChoice = dynamic_cast<juce::AudioParameterChoice*>(
        compatibility.getAPVTS().getParameter("mod_route1_destination"));
    require(legacyChoice != nullptr && legacyChoice->choices.size() == 30,
            "Legacy destination choice must retain its original 30-item range");
    constexpr float oldNormalizedChoice15 = 15.0f / 29.0f;
    legacyChoice->setValueNotifyingHost(oldNormalizedChoice15);
    require(std::abs(compatibility.getAPVTS().getRawParameterValue("mod_route1_destination")->load()
                     - 15.0f) < 0.0001f,
            "Existing normalized host automation must still select its original choice index");

    auto* auxiliaryChoice = dynamic_cast<juce::AudioParameterChoice*>(
        compatibility.getAPVTS().getParameter("mod_route1_aux_destination"));
    require(auxiliaryChoice != nullptr && auxiliaryChoice->choices.size() == 3
            && auxiliaryChoice->getIndex() == 0,
            "Auxiliary destination must have a separate default-off three-choice parameter");

    for (const auto auxiliaryDestination : { 1.0f, 2.0f })
    {
        CORESynthAudioProcessor direct, routed;
        TemporaryWav samplerWav;
        init(direct, 48000.0);
        init(routed, 48000.0);
        silenceOscillators(direct);
        silenceOscillators(routed);
        loadSamplerFixture(direct, samplerWav);
        loadSamplerFixture(routed, samplerWav);
        set(routed, "mod_route1_source", static_cast<float>(coresynth::modulation::Source::velocity));
        set(routed, "mod_route1_aux_destination", auxiliaryDestination);
        set(routed, "mod_route1_depth", 1.0f);
        const auto directAudio = render(direct, 8000, 69, 1.0f);
        const auto routedAudio = render(routed, 8000, 69, 1.0f);
        require(rms(directAudio, 3000, 7000) < 0.000001f
                && rms(routedAudio, 3000, 7000) > 0.005f,
                "Auxiliary modulation destination must control its dedicated generator");
    }
}

void testMacroModulation()
    {
        CORESynthAudioProcessor reference, routed, zeroMacro;
        for (auto* synth : { &reference, &routed, &zeroMacro })
        {
            init(*synth, 48000.0);
            set(*synth, "osc1_level", 0.0f);
            set(*synth, "sustain", 1.0f);
        }
        set(reference, "osc1_level", 0.5f);
        set(reference, "sub_level", 0.5f);
        set(reference, "master", 0.5f);
        for (auto* synth : { &routed, &zeroMacro })
        {
            set(*synth, "mod_route1_source", 3.0f);
            set(*synth, "mod_route1_macro_source", 8.0f);
            set(*synth, "mod_route1_destination", 1.0f);
            set(*synth, "mod_route1_aux_destination", 1.0f);
            set(*synth, "mod_route1_depth", 1.0f);
            set(*synth, "mod_route2_source", 0.0f);
            set(*synth, "mod_route2_macro_source", 8.0f);
            set(*synth, "mod_route2_destination", static_cast<float>(coresynth::modulation::Destination::master));
            set(*synth, "mod_route2_depth", -1.0f);
        }
        set(routed, "macro8", 0.5f);
        const auto expected = render(reference, 8000, 69, 1.0f);
        const auto actual = render(routed, 8000, 69, 1.0f);
        const auto silent = render(zeroMacro, 8000, 69, 1.0f);
        require(rms(expected, 3000, 7000) > 0.01f && rms(silent, 3000, 7000) < 0.000001f,
                "A selected zero macro must override the legacy source for voice and auxiliary destinations");
        for (int channel = 0; channel < 2; ++channel)
            for (int i = 0; i < actual.getNumSamples(); ++i)
                require(std::abs(actual.getSample(channel, i) - expected.getSample(channel, i)) < 0.00001f,
                        "One macro must drive voice, auxiliary and global master routes with signed depth");
        require(std::abs(routed.getAPVTS().getRawParameterValue("osc1_level")->load()) < 0.000001f
                && std::abs(routed.getAPVTS().getRawParameterValue("sub_level")->load()) < 0.000001f
                && std::abs(routed.getAPVTS().getRawParameterValue("master")->load() - 1.0f) < 0.000001f,
                "Macro modulation must not mutate target parameters");

        CORESynthAudioProcessor noiseOn, noiseOff;
        TemporaryWav samplerWav;
        for (auto* synth : { &noiseOn, &noiseOff })
        {
            init(*synth, 48000.0);
            silenceOscillators(*synth);
            loadSamplerFixture(*synth, samplerWav);
            set(*synth, "noise_level", 0.5f);
            set(*synth, "mod_route1_macro_source", 1.0f);
            set(*synth, "mod_route1_aux_destination", 2.0f);
            set(*synth, "mod_route1_depth", -1.0f);
        }
        set(noiseOff, "macro1", 0.5f);
        const auto audibleNoise = render(noiseOn, 8000, 69, 1.0f);
        const auto mutedNoise = render(noiseOff, 8000, 69, 1.0f);
        require(rms(audibleNoise, 3000, 7000) > 0.005f && rms(mutedNoise, 3000, 7000) < 0.000001f,
                "Negative macro depth must attenuate the noise auxiliary destination");

        CORESynthAudioProcessor directFx, routedFx, legacy;
        for (auto* synth : { &directFx, &routedFx, &legacy })
        {
            init(*synth, 48000.0);
            set(*synth, "fx_drive_mix", 1.0f);
            set(*synth, "sustain", 1.0f);
        }
        set(directFx, "fx_drive", 0.5f);
        set(routedFx, "macro1", 0.5f);
        for (auto* synth : { &routedFx, &legacy })
        {
            set(*synth, "mod_route1_source", 3.0f);
            set(*synth, "mod_route1_destination", static_cast<float>(coresynth::modulation::Destination::drive));
            set(*synth, "mod_route1_depth", 1.0f);
        }
        set(routedFx, "mod_route1_macro_source", 1.0f);
        const auto directAudio = render(directFx, 8000, 69, 1.0f);
        const auto routedAudio = render(routedFx, 8000, 69, 1.0f);
        const auto legacyAudio = render(legacy, 8000, 69, 1.0f);
        double legacyDifference = 0.0;
        for (int i = 3000; i < 7000; ++i)
        {
            require(std::abs(directAudio.getSample(0, i) - routedAudio.getSample(0, i)) < 0.00001f,
                    "Macro override must control global effect destinations");
            legacyDifference += std::abs(directAudio.getSample(0, i) - legacyAudio.getSample(0, i));
        }
        require(legacyDifference > 1.0, "None macro source must retain legacy velocity modulation");
    }

void testMacroParametersAndState()
    {
        CORESynthAudioProcessor source, restored;
        auto* legacySource = dynamic_cast<juce::AudioParameterChoice*>(source.getAPVTS().getParameter("mod_route1_source"));
        auto* legacyDestination = dynamic_cast<juce::AudioParameterChoice*>(source.getAPVTS().getParameter("mod_route1_destination"));
        auto* auxiliary = dynamic_cast<juce::AudioParameterChoice*>(source.getAPVTS().getParameter("mod_route1_aux_destination"));
        auto* macroSource = dynamic_cast<juce::AudioParameterChoice*>(source.getAPVTS().getParameter("mod_route1_macro_source"));
        require(legacySource != nullptr && legacySource->choices.size() == 4
                && legacySource->choices[3] == "Velocity"
                && legacyDestination != nullptr && legacyDestination->choices.size() == 30
                && auxiliary != nullptr && auxiliary->choices.size() == 3
                && macroSource != nullptr && macroSource->choices.size() == 9 && macroSource->getIndex() == 0,
                "Macro selector must be separate and preserve all legacy choice ranges");
        legacySource->setValueNotifyingHost(2.0f / 3.0f);
        legacyDestination->setValueNotifyingHost(15.0f / 29.0f);
        auxiliary->setValueNotifyingHost(0.5f);
        require(legacySource->getIndex() == 2 && legacyDestination->getIndex() == 15
                && auxiliary->getIndex() == 1, "Existing normalized choice automation must retain its indices");

        for (std::size_t i = 0; i < coresynth::modulation::macroParameterIds.size(); ++i)
        {
            const auto* valueId = coresynth::modulation::macroParameterIds[i];
            const auto* choiceId = coresynth::modulation::macroSourceParameterIds[i];
            require(std::abs(source.getAPVTS().getRawParameterValue(valueId)->load()) < 0.000001f
                    && std::abs(source.getAPVTS().getRawParameterValue(choiceId)->load()) < 0.000001f,
                    "All macro values and selectors must default to zero");
            set(source, valueId, static_cast<float>(i + 1) / 10.0f);
            set(source, choiceId, static_cast<float>(i + 1));
            set(restored, valueId, 1.0f);
            set(restored, choiceId, 8.0f);
        }
        juce::MemoryBlock state;
        source.getStateInformation(state);
        restore(restored, state);
        for (std::size_t i = 0; i < coresynth::modulation::macroParameterIds.size(); ++i)
            require(std::abs(restored.getAPVTS().getRawParameterValue(coresynth::modulation::macroParameterIds[i])->load()
                             - static_cast<float>(i + 1) / 10.0f) < 0.00001f
                    && std::abs(restored.getAPVTS().getRawParameterValue(coresynth::modulation::macroSourceParameterIds[i])->load()
                                - static_cast<float>(i + 1)) < 0.000001f,
                    "Macro values and selectors must round-trip in state");

        auto oldState = source.getAPVTS().copyState();
        for (const auto* id : coresynth::modulation::macroParameterIds)
            oldState.removeChild(oldState.getChildWithProperty("id", id), nullptr);
        for (const auto* id : coresynth::modulation::macroSourceParameterIds)
            oldState.removeChild(oldState.getChildWithProperty("id", id), nullptr);
        juce::MemoryBlock oldData;
        if (auto xml = oldState.createXml())
            juce::AudioProcessor::copyXmlToBinary(*xml, oldData);
        restore(restored, oldData);
        for (std::size_t i = 0; i < coresynth::modulation::macroParameterIds.size(); ++i)
        {
            require(std::abs(restored.getAPVTS().getRawParameterValue(coresynth::modulation::macroParameterIds[i])->load()) < 0.000001f
                    && std::abs(restored.getAPVTS().getRawParameterValue(coresynth::modulation::macroSourceParameterIds[i])->load()) < 0.000001f,
                    "Missing macro parameters must reset when restoring an older state");
        }
        auto partialState = source.getAPVTS().copyState();
        partialState.removeChild(partialState.getChildWithProperty("id", "macro1"), nullptr);
        partialState.removeChild(partialState.getChildWithProperty("id", "mod_route2_macro_source"), nullptr);
        set(restored, "macro1", 1.0f);
        set(restored, "mod_route2_macro_source", 8.0f);
        juce::MemoryBlock partialData;
        if (auto xml = partialState.createXml())
            juce::AudioProcessor::copyXmlToBinary(*xml, partialData);
        restore(restored, partialData);
        require(std::abs(restored.getAPVTS().getRawParameterValue("macro1")->load()) < 0.000001f
                && std::abs(restored.getAPVTS().getRawParameterValue("mod_route2_macro_source")->load()) < 0.000001f
                && std::abs(restored.getAPVTS().getRawParameterValue("macro2")->load() - 0.2f) < 0.000001f
                && std::abs(restored.getAPVTS().getRawParameterValue("mod_route1_macro_source")->load() - 1.0f) < 0.000001f,
                "Partially missing macro state must reset only missing parameters");
        source.loadFactoryPreset(0);
        for (std::size_t i = 0; i < coresynth::modulation::macroParameterIds.size(); ++i)
            require(std::abs(source.getAPVTS().getRawParameterValue(coresynth::modulation::macroParameterIds[i])->load()) < 0.000001f
                    && std::abs(source.getAPVTS().getRawParameterValue(coresynth::modulation::macroSourceParameterIds[i])->load()) < 0.000001f,
                    "Factory preset loading must reset all macro values and selectors");
    }

void testSubAndNoiseSimultaneousModulation()
{
    CORESynthAudioProcessor legacyOnly, auxiliaryOnly, simultaneous;
    for (auto* synth : { &legacyOnly, &auxiliaryOnly, &simultaneous })
    {
        init(*synth, 48000.0);
        silenceOscillators(*synth);
        set(*synth, "mod_route1_source", static_cast<float>(coresynth::modulation::Source::velocity));
        set(*synth, "mod_route1_depth", 1.0f);
    }
    set(legacyOnly, "mod_route1_destination",
        static_cast<float>(coresynth::modulation::Destination::osc1Level));
    set(simultaneous, "mod_route1_destination",
        static_cast<float>(coresynth::modulation::Destination::osc1Level));
    set(auxiliaryOnly, "mod_route1_aux_destination", 1.0f);
    set(simultaneous, "mod_route1_aux_destination", 1.0f);
    const auto legacyAudio = render(legacyOnly, 8000, 69, 1.0f);
    const auto auxiliaryAudio = render(auxiliaryOnly, 8000, 69, 1.0f);
    const auto bothAudio = render(simultaneous, 8000, 69, 1.0f);
    for (int i = 0; i < bothAudio.getNumSamples(); ++i)
        require(std::abs(bothAudio.getSample(0, i)
                         - legacyAudio.getSample(0, i) - auxiliaryAudio.getSample(0, i)) < 0.00001f
                && std::abs(bothAudio.getSample(1, i)
                            - legacyAudio.getSample(1, i) - auxiliaryAudio.getSample(1, i)) < 0.00001f,
                "Legacy and auxiliary destinations on one route must both remain active");
}

void testOscillatorUnison()
{
    const auto renderWith = [](int voices, float detune, float spread)
    {
        CORESynthAudioProcessor synth;
        init(synth, 48000.0);
        set(synth, "sustain", 1.0f);
        set(synth, "osc1_pan", 0.0f);
        set(synth, "osc1_unison", static_cast<float>(voices));
        set(synth, "osc1_unison_detune", detune);
        set(synth, "osc1_unison_spread", spread);
        return render(synth, 24000, 57, 0.8f);
    };

    const auto single = renderWith(1, 1.0f, 1.0f);
    double singleDifference = 0.0;
    for (int i = 4800; i < 24000; ++i)
        singleDifference += std::abs(single.getSample(0, i) - single.getSample(1, i));

    const auto wide = renderWith(5, 1.0f, 1.0f);
    const auto left = channelRms(wide, 0, 4800, 24000);
    const auto right = channelRms(wide, 1, 4800, 24000);
    double difference = 0.0;
    for (int i = 4800; i < 24000; ++i)
        difference += std::abs(wide.getSample(0, i) - wide.getSample(1, i));
    require(left > 0.01f && right > 0.01f, "Unison voices must produce sound on both channels");
    require(difference > singleDifference * 2.0 + 19200.0 * 0.005,
            "Unison spread must widen the stereo image");
    require(left < channelRms(single, 0, 4800, 24000) * 3.0f,
            "Unison gain must be normalised");

    CORESynthAudioProcessor source;
    set(source, "osc2_unison", 7.0f);
    set(source, "osc2_unison_detune", 0.9f);
    auto oldState = source.getAPVTS().copyState();
    for (int i = oldState.getNumChildren(); --i >= 0;)
        if (oldState.getChild(i).getProperty("id").toString().contains("_unison"))
            oldState.removeChild(i, nullptr);
    juce::MemoryBlock oldData;
    if (auto xml = oldState.createXml())
        juce::AudioProcessor::copyXmlToBinary(*xml, oldData);
    CORESynthAudioProcessor restored;
    set(restored, "osc2_unison", 6.0f);
    restore(restored, oldData);
    require(std::abs(restored.getAPVTS().getRawParameterValue("osc2_unison")->load() - 1.0f) < 0.0001f
            && std::abs(restored.getAPVTS().getRawParameterValue("osc2_unison_detune")->load() - 0.2f) < 0.0001f,
            "Unison must default to one voice when loading an older state");
}

void testMasterOutputMeter()
{
    CORESynthAudioProcessor synth;
    init(synth, 48000.0);
    set(synth, "sustain", 1.0f);
    const auto rendered = render(synth, 4800, 69, 1.0f);
    const auto measuredLeft = synth.consumeOutputPeak(0);
    const auto measuredRight = synth.consumeOutputPeak(1);
    require(measuredLeft > 0.01f && measuredRight > 0.01f,
            "Master meter must report post-master stereo output");
    require(std::abs(measuredLeft - channelRms(rendered, 0, 0, 4800)) > 0.0f,
            "Master meter must report peak level rather than RMS level");
    require(std::abs(synth.consumeOutputPeak(0)) < 0.000001f
            && std::abs(synth.consumeOutputPeak(1)) < 0.000001f,
            "Master meter peak must clear after the UI consumes it");
}

void testSampleRatesAndState()
{
    for (double rate : { 8000.0, 11025.0, 44100.0, 48000.0, 96000.0 })
    {
        CORESynthAudioProcessor synth;
        init(synth, rate);
        set(synth, "filter1_type", 0.0f);
        set(synth, "filter2_type", 0.0f);
        set(synth, "cutoff1", 20000.0f);
        set(synth, "cutoff2", 20000.0f);
        auto buffer = render(synth, 2000, 84, 1.0f);
        require(rms(buffer, 0, 2000) > 0.0f, "Synth must produce sound at supported sample rates");
    }

    CORESynthAudioProcessor source, restored;
    set(source, "filter1_type", 2.0f);
    set(source, "osc1_type", 2.0f);
    set(source, "sustain", 0.4f);
    set(source, "osc1_pulse_width", 0.25f);
    juce::MemoryBlock state;
    source.getStateInformation(state);
    restore(restored, state);
    require(restored.getAPVTS().getRawParameterValue("filter1_type")->load() == 2.0f,
            "Filter type must survive state restore");
    require(restored.getAPVTS().getRawParameterValue("osc1_type")->load() == 2.0f,
            "Waveform must survive state restore");
    require(std::abs(restored.getAPVTS().getRawParameterValue("sustain")->load() - 0.4f) < 0.0001f,
            "Envelope must survive state restore");
    require(std::abs(restored.getAPVTS().getRawParameterValue("osc1_pulse_width")->load() - 0.25f) < 0.0001f,
            "Pulse width must survive state restore");

    CORESynthAudioProcessor oldVersion, loadingOldState;
    set(loadingOldState, "osc1_pulse_width", 0.8f);
    set(loadingOldState, "sub_level", 0.7f);
    set(loadingOldState, "sub_wave", 1.0f);
    set(loadingOldState, "sub_octave", 1.0f);
    set(loadingOldState, "noise_level", 0.6f);
    for (const auto* id : coresynth::modulation::auxiliaryDestinationParameterIdsByRoute)
        set(loadingOldState, id, 2.0f);
    for (const auto* id : coresynth::modulation::extraSourceParameterIdsByRoute)
        set(loadingOldState, id, 2.0f);
    auto oldState = oldVersion.getAPVTS().copyState();
    oldState.removeChild(oldState.getChildWithProperty("id", "osc1_pulse_width"), nullptr);
    for (const auto* id : { "sub_level", "sub_wave", "sub_octave", "noise_level" })
        oldState.removeChild(oldState.getChildWithProperty("id", id), nullptr);
    for (const auto* id : coresynth::modulation::auxiliaryDestinationParameterIdsByRoute)
        oldState.removeChild(oldState.getChildWithProperty("id", id), nullptr);
    for (const auto* id : coresynth::modulation::extraSourceParameterIdsByRoute)
        oldState.removeChild(oldState.getChildWithProperty("id", id), nullptr);
    juce::MemoryBlock oldStateData;
    if (auto oldStateXml = oldState.createXml())
        juce::AudioProcessor::copyXmlToBinary(*oldStateXml, oldStateData);
    restore(loadingOldState, oldStateData);
    require(std::abs(loadingOldState.getAPVTS().getRawParameterValue("osc1_pulse_width")->load() - 0.5f) < 0.0001f,
            "Pulse width must default safely when loading an older state");
    require(std::abs(loadingOldState.getAPVTS().getRawParameterValue("sub_level")->load()) < 0.000001f
            && std::abs(loadingOldState.getAPVTS().getRawParameterValue("sub_wave")->load()) < 0.000001f
            && std::abs(loadingOldState.getAPVTS().getRawParameterValue("sub_octave")->load()) < 0.000001f
            && std::abs(loadingOldState.getAPVTS().getRawParameterValue("noise_level")->load()) < 0.000001f,
            "Missing Sub and Noise parameters must reset to defaults when old state is loaded");
    for (const auto* id : coresynth::modulation::auxiliaryDestinationParameterIdsByRoute)
        require(std::abs(loadingOldState.getAPVTS().getRawParameterValue(id)->load()) < 0.000001f,
                "Missing auxiliary destinations must reset to Off when old state is loaded");
    for (const auto* id : coresynth::modulation::extraSourceParameterIdsByRoute)
        require(std::abs(loadingOldState.getAPVTS().getRawParameterValue(id)->load()) < 0.000001f,
                "Missing extra route sources must reset to None when old state is loaded");

    set(source, "sub_level", 0.65f);
    set(source, "sub_wave", 1.0f);
    set(source, "sub_octave", 1.0f);
    set(source, "noise_level", 0.4f);
    set(source, "mod_route2_aux_destination", 2.0f);
    juce::MemoryBlock generatorState;
    source.getStateInformation(generatorState);
    restore(restored, generatorState);
    require(std::abs(restored.getAPVTS().getRawParameterValue("sub_level")->load() - 0.65f) < 0.001f
            && std::abs(restored.getAPVTS().getRawParameterValue("sub_wave")->load() - 1.0f) < 0.000001f
            && std::abs(restored.getAPVTS().getRawParameterValue("sub_octave")->load() - 1.0f) < 0.000001f
            && std::abs(restored.getAPVTS().getRawParameterValue("noise_level")->load() - 0.4f) < 0.001f
            && std::abs(restored.getAPVTS().getRawParameterValue("mod_route2_aux_destination")->load() - 2.0f) < 0.000001f,
            "Sub and Noise settings and auxiliary routes must survive state roundtrip");
}

void testMixAndEffects()
{
    CORESynthAudioProcessor left, right;
    init(left, 48000.0);
    init(right, 48000.0);
    set(left, "osc1_pan", -1.0f);
    set(right, "osc1_pan", 1.0f);
    const auto leftPan = render(left, 4800, 69, 1.0f);
    const auto rightPan = render(right, 4800, 69, 1.0f);
    require(channelRms(leftPan, 0, 1500, 4000) > channelRms(leftPan, 1, 1500, 4000) * 100.0f,
            "Oscillator pan must route the signal left");
    require(channelRms(rightPan, 1, 1500, 4000) > channelRms(rightPan, 0, 1500, 4000) * 100.0f,
            "Oscillator pan must route the signal right");

    CORESynthAudioProcessor dry, delayed;
    init(dry, 48000.0);
    init(delayed, 48000.0);
    for (auto* synth : { &dry, &delayed })
    {
        set(*synth, "release", 0.01f);
        set(*synth, "fx_delay_time", 20.0f);
        set(*synth, "fx_delay_feedback", 0.6f);
    }
    set(delayed, "fx_delay_mix", 0.8f);
    const auto dryAudio = render(dry, 6000, 69, 1.0f, 300);
    const auto wetAudio = render(delayed, 6000, 69, 1.0f, 300);
    const auto dryTail = channelRms(dryAudio, 0, 2200, 5800);
    const auto wetTail = channelRms(wetAudio, 0, 2200, 5800);
    require(wetTail > dryTail * 4.0f && wetTail > 0.0001f,
            "Delay must produce an audible tail after the note ends");

    CORESynthAudioProcessor clean, reverberant;
    init(clean, 48000.0);
    init(reverberant, 48000.0);
    for (auto* synth : { &clean, &reverberant })
        set(*synth, "release", 0.01f);
    set(reverberant, "fx_reverb_mix", 0.8f);
    const auto cleanAudio = render(clean, 6000, 69, 1.0f, 300);
    const auto reverbAudio = render(reverberant, 6000, 69, 1.0f, 300);
    require(channelRms(reverbAudio, 0, 2200, 5800) > channelRms(cleanAudio, 0, 2200, 5800) * 4.0f,
            "Reverb must produce an audible tail after the note ends");
}

void testFactoryPresets()
{
    const auto& presets = coresynth::getFactoryPresets();
    require(presets.size() == 200, "Factory bank must contain exactly 200 presets");
    std::set<juce::String> names;
    bool families[3] {};
    juce::StringArray genres;
    for (const auto& preset : presets)
    {
        require(names.insert(preset.name).second, "Factory preset names must be unique");
        families[static_cast<unsigned int>(preset.family)] = true;
        if (!genres.contains(preset.genre))
            genres.add(preset.genre);
    }
    require(families[0] && families[1] && families[2],
            "Factory bank must include analog, digital, and hybrid families");
    require(genres.size() == 20, "Factory bank must cover 20 electronic genres");

    CORESynthAudioProcessor synth;
    set(synth, "sub_level", 0.8f);
    set(synth, "sub_wave", 1.0f);
    set(synth, "sub_octave", 1.0f);
    set(synth, "noise_level", 0.7f);
    for (const auto* id : coresynth::modulation::auxiliaryDestinationParameterIdsByRoute)
        set(synth, id, 2.0f);
    synth.loadFactoryPreset(0);
    require(std::abs(synth.getAPVTS().getRawParameterValue("sub_level")->load()) < 0.000001f
            && std::abs(synth.getAPVTS().getRawParameterValue("sub_wave")->load()) < 0.000001f
            && std::abs(synth.getAPVTS().getRawParameterValue("sub_octave")->load()) < 0.000001f
            && std::abs(synth.getAPVTS().getRawParameterValue("noise_level")->load()) < 0.000001f,
            "Factory preset selection must reset Sub, Noise, and auxiliary destination parameters");
    for (const auto* id : coresynth::modulation::auxiliaryDestinationParameterIdsByRoute)
        require(std::abs(synth.getAPVTS().getRawParameterValue(id)->load()) < 0.000001f,
                "Factory preset selection must reset every auxiliary destination");
    const auto firstCutoff = synth.getAPVTS().getRawParameterValue("cutoff1")->load();
    const auto firstEngine = synth.getAPVTS().getRawParameterValue("osc1_engine")->load();
    synth.loadFactoryPreset(199);
    require(std::abs(synth.getAPVTS().getRawParameterValue("cutoff1")->load() - firstCutoff) > 1.0f,
            "Selecting a factory preset must load its sound parameters");
    require(std::abs(synth.getAPVTS().getRawParameterValue("osc1_engine")->load() - firstEngine) > 0.001f,
            "Factory presets must vary oscillator engines");

    set(synth, "fx_reverb_mix", 0.63f);
    juce::MemoryBlock state;
    synth.getStateInformation(state);
    CORESynthAudioProcessor restored;
    restore(restored, state);
    require(std::abs(restored.getAPVTS().getRawParameterValue("fx_reverb_mix")->load() - 0.63f) < 0.001f,
            "New effect parameters must survive host state restore");
}

juce::Component* findComponent(juce::Component& parent, const juce::String& id)
{
    for (auto* child : parent.getChildren())
    {
        if (child->getComponentID() == id)
            return child;
        if (auto* match = findComponent(*child, id))
            return match;
    }
    return nullptr;
}

void testEditor()
{
    juce::ScopedJuceInitialiser_GUI gui;
    CORESynthAudioProcessor synth;
    synth.prepareToPlay(48000.0, 256);
    std::unique_ptr<juce::AudioProcessorEditor> editor(synth.createEditor());
    require(editor != nullptr, "Editor must be created");
    auto* coreEditor = dynamic_cast<CORESynthAudioProcessorEditor*>(editor.get());
    require(coreEditor != nullptr, "Expected the CORE//SYNTH editor");
    require(editor->getWidth() <= 1200 && editor->getHeight() <= 720,
            "Editor must fit on a 1280x800 screen with host window chrome");
    editor->setVisible(true);
    auto* master = dynamic_cast<juce::Slider*>(findComponent(*editor, "master"));
    auto* masterMeter = findComponent(*editor, "master_output_meter");
    require(master != nullptr && master->isVisible() && masterMeter != nullptr
            && masterMeter->isVisible(),
            "Master volume and stereo meter must be visible on the OSC page");
    auto* envelopeAttack = findComponent(*editor, "attack");
    auto* lfoRate = findComponent(*editor, "lfo_rate");
    require(envelopeAttack != nullptr && envelopeAttack->isVisible()
            && lfoRate != nullptr && lfoRate->isVisible(),
            "The OSC page must include working envelope and LFO controls");

    juce::StringArray sliders {
        "cutoff1", "resonance1", "cutoff2", "resonance2",
        "attack", "decay", "sustain", "release", "lfo_rate", "lfo_depth", "master",
        "glide", "transpose", "bend_range", "sub_level", "noise_level",
        "sampler_tune", "sampler_start", "sampler_pan",
        "fx_drive", "fx_drive_mix", "fx_delay_time", "fx_delay_feedback",
        "fx_delay_mix", "fx_reverb_room", "fx_reverb_damping", "fx_reverb_mix",
        "spectral_blur", "spectral_shift", "spectral_mix",
        "mod_route1_depth", "mod_route2_depth", "mod_route3_depth", "mod_route4_depth",
        "mod_route5_depth", "mod_route6_depth", "mod_route7_depth", "mod_route8_depth"
    };
    juce::StringArray combos { "filter1_type", "filter2_type", "spectral_freeze" };
    for (int i = 1; i <= 4; ++i)
    {
        const auto prefix = "osc" + juce::String(i);
        sliders.add(prefix + "_level");
        sliders.add(prefix + "_pan");
        sliders.add(prefix + "_detune");
        sliders.add(prefix + "_pulse_width");
        combos.add(prefix + "_engine");
        combos.add(prefix + "_type");
        if (i <= 3)
            sliders.add(prefix + "_wt_position");
    }
    for (int i = 1; i <= coresynth::modulation::routeCount; ++i)
    {
        const auto prefix = "mod_route" + juce::String(i);
        sliders.add("macro" + juce::String(i));
        combos.add(prefix + "_source");
        combos.add(prefix + "_destination");
        combos.add(prefix + "_aux_destination");
        combos.add(prefix + "_macro_source");
    }

    std::vector<std::pair<juce::String, juce::Rectangle<int>>> visibleControls;
    const auto checkLayout = [&editor, &visibleControls](juce::Component& component,
                                                        const juce::String& id)
    {
        const auto bounds = editor->getLocalArea(&component, component.getLocalBounds());
        require(!bounds.isEmpty() && editor->getLocalBounds().contains(bounds),
                "Controls must fit inside the editor");
        for (auto* parent = &component; parent != editor.get(); parent = parent->getParentComponent())
            if (parent == nullptr || !parent->isVisible())
                return;
        for (const auto& other : visibleControls)
            if (bounds.intersects(other.second))
                throw std::runtime_error(("Overlapping controls: " + id + " and " + other.first).toStdString());
        visibleControls.emplace_back(id, bounds);
    };

    for (const auto& id : sliders)
    {
        auto* slider = dynamic_cast<juce::Slider*>(findComponent(*editor, id));
        if (slider == nullptr)
            throw std::runtime_error(("Missing slider: " + id).toStdString());
        checkLayout(*slider, id);
        auto* parameter = synth.getAPVTS().getParameter(id);
        require(parameter != nullptr, "Slider parameter must exist");
        const auto parameterValue = parameter->convertFrom0to1(0.7f);
        parameter->setValueNotifyingHost(parameter->convertTo0to1(parameterValue));
        require(std::abs(slider->getValue() - parameterValue) < 0.001,
                "Slider must reflect host parameter changes");
        const auto sliderValue = parameter->convertFrom0to1(0.3f);
        slider->setValue(sliderValue, juce::sendNotificationSync);
        require(std::abs(synth.getAPVTS().getRawParameterValue(id)->load() - sliderValue) < 0.001,
                "Slider must update its parameter");
    }

    for (const auto& id : combos)
    {
        auto* combo = dynamic_cast<juce::ComboBox*>(findComponent(*editor, id));
        if (combo == nullptr)
            throw std::runtime_error(("Missing selector: " + id).toStdString());
        checkLayout(*combo, id);
        combo->setSelectedItemIndex(2, juce::sendNotificationSync);
        require(synth.getAPVTS().getRawParameterValue(id)->load() == 2.0f,
                "Selector must update its parameter");
        set(synth, id.toRawUTF8(), 0.0f);
        require(combo->getSelectedItemIndex() == 0,
                "Selector must reflect host parameter changes");
    }
    for (const auto* id : { "sub_wave", "sub_octave" })
    {
        auto* combo = dynamic_cast<juce::ComboBox*>(findComponent(*editor, id));
        require(combo != nullptr && combo->isVisible(), "Sub selectors must be visible");
        checkLayout(*combo, id);
        combo->setSelectedItemIndex(1, juce::sendNotificationSync);
        require(std::abs(synth.getAPVTS().getRawParameterValue(id)->load() - 1.0f) < 0.001f,
                "Sub selectors must update their host parameters");
        set(synth, id, 0.0f);
        require(combo->getSelectedItemIndex() == 0, "Sub selectors must reflect host changes");
    }
    for (const auto* id : { "sampler_root", "sampler_display", "sampler_loop" })
    {
        auto* component = findComponent(*editor, id);
        require(component != nullptr && component->isVisible(), "Sampler controls must be visible on OSC");
        checkLayout(*component, id);
    }
    if (auto* loop = dynamic_cast<juce::Button*>(findComponent(*editor, "sampler_loop")))
    {
        loop->setToggleState(true, juce::sendNotificationSync);
        require(synth.getAPVTS().getRawParameterValue("sampler_loop")->load() > 0.5f,
                "Sampler loop button must update its parameter");
        loop->setToggleState(false, juce::sendNotificationSync);
    }

    juce::Component* displays[4] {};
    for (int i = 0; i < 4; ++i)
    {
        const auto id = "osc" + juce::String(i + 1) + "_display";
        displays[i] = findComponent(*editor, id);
        if (displays[i] == nullptr)
            throw std::runtime_error(("Missing oscillator waveform display: " + id).toStdString());
        require(displays[i]->getWidth() >= 180 && displays[i]->getHeight() >= 60,
                "Oscillator waveform display must be readable");
        checkLayout(*displays[i], id);
    }
    for (int i = 1; i <= 3; ++i)
    {
        const auto id = "osc" + juce::String(i) + "_wavetable";
        auto* button = findComponent(*editor, id);
        require(button != nullptr && button->isVisible(), "Wavetable controls must be visible");
        checkLayout(*button, id);
    }

    const auto displayImage = [](juce::Component& component)
    {
        juce::Image image(juce::Image::ARGB, component.getWidth(), component.getHeight(), true);
        juce::Graphics graphics(image);
        component.paintEntireComponent(graphics, true);
        std::uint64_t checksum = 0;
        for (int y = 0; y < image.getHeight(); ++y)
            for (int x = 0; x < image.getWidth(); ++x)
                checksum = checksum * 33u + image.getPixelAt(x, y).getARGB();
        return checksum;
    };

    const auto sampleFile = juce::File::getCurrentWorkingDirectory().getChildFile(
        "coresynth-gui-sample-" + juce::Uuid().toString() + ".wav");
    struct SampleFileCleanup
    {
        juce::File file;
        ~SampleFileCleanup() { file.deleteFile(); }
    } sampleFileCleanup { sampleFile };
    juce::MemoryOutputStream wav;
    constexpr int sampleFrames = 256;
    wav.write("RIFF", 4);
    wav.writeInt(36 + sampleFrames * 2);
    wav.write("WAVEfmt ", 8);
    wav.writeInt(16);
    wav.writeShort(1);
    wav.writeShort(1);
    wav.writeInt(44100);
    wav.writeInt(88200);
    wav.writeShort(2);
    wav.writeShort(16);
    wav.write("data", 4);
    wav.writeInt(sampleFrames * 2);
    for (int i = 0; i < sampleFrames; ++i)
        wav.writeShort(static_cast<short>((i % 64 - 32) * 700));
    require(sampleFile.replaceWithData(wav.getData(), wav.getDataSize()),
            "Create GUI WAV fixture");
    for (int i = 0; i < 3; ++i)
    {
        const auto prefix = "osc" + juce::String(i + 1);
        auto* dropTarget = dynamic_cast<juce::FileDragAndDropTarget*>(displays[i]);
        auto* sampleToggle = dynamic_cast<juce::Button*>(findComponent(*editor, prefix + "_sample_enabled"));
        auto* loop = dynamic_cast<juce::Button*>(findComponent(*editor, prefix + "_sample_loop"));
        auto* granularToggle = dynamic_cast<juce::Button*>(findComponent(*editor, prefix + "_granular_enabled"));
        auto* scan = dynamic_cast<juce::Slider*>(findComponent(*editor, prefix + "_sample_position"));
        auto* grainSize = dynamic_cast<juce::Slider*>(findComponent(*editor, prefix + "_grain_size"));
        auto* grainDensity = dynamic_cast<juce::Slider*>(findComponent(*editor, prefix + "_grain_density"));
        auto* grainPosition = dynamic_cast<juce::Slider*>(findComponent(*editor, prefix + "_grain_position"));
        auto* grainPitch = dynamic_cast<juce::Slider*>(findComponent(*editor, prefix + "_grain_pitch"));
        require(dropTarget != nullptr && sampleToggle != nullptr && loop != nullptr && scan != nullptr
                && granularToggle != nullptr && grainSize != nullptr && grainDensity != nullptr
                && grainPosition != nullptr && grainPitch != nullptr,
                "Each main oscillator must expose the granular controls and sample drop target");
        const auto previousImage = displayImage(*displays[i]);
        juce::StringArray files { sampleFile.getFullPathName() };
        require(dropTarget->isInterestedInFileDrag(files), "The waveform must accept WAV drops");
        dropTarget->filesDropped(files, 0, 0);
        require(sampleToggle->getToggleState() && scan->isVisible() && loop->isVisible()
                && synth.getSampleForDisplay(i) != nullptr,
                "Dropping a sample must activate sample mode and its controls");
        const auto checkOscillatorLayout = [&](bool granularMode)
        {
            std::vector<std::pair<juce::String, juce::Rectangle<int>>> regions;
            const int x = 20 + i * 282;
            const juce::Rectangle<int> panel(x, 112, 272, 262);
            regions.emplace_back("header", juce::Rectangle<int>(x + 24, 123, 145, 20));
            const auto add = [&](juce::Component* component, const juce::String& name)
            {
                require(component != nullptr && component->isVisible(), "Required OSC control must be visible");
                const auto bounds = editor->getLocalArea(component, component->getLocalBounds());
                require(!bounds.isEmpty() && panel.contains(bounds), "OSC control must fit its panel");
                for (const auto& region : regions)
                    if (region.second.intersects(bounds))
                        throw std::runtime_error(("Overlapping OSC regions: " + name + " and " + region.first).toStdString());
                regions.emplace_back(name, bounds);
            };
            add(sampleToggle, "sample");
            add(loop, "loop");
            add(granularToggle, "grain mode");
            add(displays[i], "waveform");
            for (const auto* suffix : { "_detune", "_level" })
            {
                add(findComponent(*editor, prefix + suffix), prefix + suffix);
                add(findComponent(*editor, prefix + suffix + "_label"), prefix + suffix + " label");
            }
            if (granularMode)
            {
                for (const auto* suffix : { "_grain_size", "_grain_density", "_grain_position", "_grain_pitch" })
                {
                    add(findComponent(*editor, prefix + suffix), prefix + suffix);
                    add(findComponent(*editor, prefix + suffix + "_label"), prefix + suffix + " label");
                }
            }
            else
            {
                add(scan, "sample scan");
                add(findComponent(*editor, prefix + "_sample_position_label"), "scan label");
            }
        };
        checkOscillatorLayout(false);
        require(displayImage(*displays[i]) != previousImage,
                "Sample display must show the loaded waveform");
        granularToggle->setToggleState(true, juce::sendNotificationSync);
        CORESynthEditorTestAccess::refreshRackStatus(*coreEditor);
        require(granularToggle->isVisible() && grainSize->isVisible() && grainDensity->isVisible()
                && grainPosition->isVisible() && grainPitch->isVisible() && !scan->isVisible()
                && synth.getAPVTS().getRawParameterValue((prefix + "_granular_enabled").toRawUTF8())->load() > 0.5f,
                "Granular mode must expose the four independent controls and hide legacy scan");
        checkOscillatorLayout(true);
        for (const auto* suffix : { "_grain_size", "_grain_density", "_grain_position", "_grain_pitch" })
        {
            const auto id = prefix + suffix;
            auto* control = dynamic_cast<juce::Slider*>(findComponent(*editor, id));
            auto* parameter = synth.getAPVTS().getParameter(id);
            require(control != nullptr && parameter != nullptr
                    && control->getSliderStyle() == juce::Slider::LinearBar
                    && control->getWidth() >= 70 && control->getHeight() >= 20,
                    "Granular controls must provide readable editable bars");
            const auto value = parameter->convertFrom0to1(0.65f);
            control->setValue(value, juce::sendNotificationSync);
            require(std::abs(synth.getAPVTS().getRawParameterValue(id)->load() - value) < 0.01f,
                    "Granular bars must update their existing parameters");
            const auto automated = parameter->convertFrom0to1(0.25f);
            parameter->setValueNotifyingHost(parameter->convertTo0to1(automated));
            require(std::abs(control->getValue() - automated) < 0.01,
                    "Granular bars must reflect host automation");
        }
        editor->setSize(1200, 740);
        checkOscillatorLayout(true);
        editor->setSize(1160, 720);
        checkOscillatorLayout(true);
        require(editor->getLocalArea(grainSize, grainSize->getLocalBounds()).getY() < 280,
                "Granular controls must fit above the oscillator-level controls");
        juce::Component* grainComponents[] { grainSize, grainDensity, grainPosition, grainPitch };
        juce::Rectangle<int> grainBounds[4];
        for (int control = 0; control < 4; ++control)
        {
            grainBounds[control] = editor->getLocalArea(
                grainComponents[control], grainComponents[control]->getLocalBounds());
            require(editor->getLocalBounds().contains(grainBounds[control]),
                    "Granular controls must fit within the editor");
            for (int previous = 0; previous < control; ++previous)
                require(!grainBounds[control].intersects(grainBounds[previous]),
                        "Granular controls must not overlap one another");
        }
        grainPosition->setValue(0.0, juce::sendNotificationSync);
        const auto firstGrainStart = displayImage(*displays[i]);
        grainPosition->setValue(1.0, juce::sendNotificationSync);
        require(displayImage(*displays[i]) != firstGrainStart,
                "Granular waveform display must mark the selected source start");
        grainPosition->setValue(0.0, juce::sendNotificationSync);
        if (i == 0)
        {
            const auto preparedImage = displayImage(*displays[i]);
            synth.prepareToPlay(7000.0, 256);
            require(synth.hasGranularPreparationError()
                    && displayImage(*displays[i]) != preparedImage,
                    "Unsupported granular preparation must be visible in the waveform display");
            synth.prepareToPlay(48000.0, 256);
            require(!synth.hasGranularPreparationError()
                    && displayImage(*displays[i]) == preparedImage,
                    "Supported granular preparation must restore the waveform display");
        }
        set(synth, (prefix + "_granular_enabled").toRawUTF8(), 0.0f);
        CORESynthEditorTestAccess::refreshRackStatus(*coreEditor);
        require(!grainSize->isVisible(), "Host automation must hide granular controls when the mode is off");
        set(synth, (prefix + "_granular_enabled").toRawUTF8(), 1.0f);
        CORESynthEditorTestAccess::refreshRackStatus(*coreEditor);
        require(grainSize->isVisible(), "Host automation must reveal granular controls when the mode is on");
        granularToggle->setToggleState(false, juce::sendNotificationSync);
        CORESynthEditorTestAccess::refreshRackStatus(*coreEditor);
        sampleToggle->setToggleState(false, juce::sendNotificationSync);
        CORESynthEditorTestAccess::refreshRackStatus(*coreEditor);
        require(!scan->isVisible() && !loop->isVisible() && !granularToggle->isVisible(),
                "Leaving sample mode must hide sample-specific controls");
    }
    auto* engine = dynamic_cast<juce::ComboBox*>(findComponent(*editor, "osc1_engine"));
    auto* waveform = dynamic_cast<juce::ComboBox*>(findComponent(*editor, "osc1_type"));
    auto* pulseWidthControl = dynamic_cast<juce::Slider*>(findComponent(*editor, "osc1_pulse_width"));
    auto* wavetableToggle = dynamic_cast<juce::Button*>(findComponent(*editor, "osc1_wavetable"));
    auto* wavetablePosition = dynamic_cast<juce::Slider*>(findComponent(*editor, "osc1_wt_position"));
    require(engine != nullptr && waveform != nullptr && pulseWidthControl != nullptr
            && wavetableToggle != nullptr && wavetablePosition != nullptr,
            "Oscillator selectors, pulse-width and wavetable controls must exist");
    require(!wavetablePosition->isVisible(), "Wavetable position must be hidden in legacy mode");
    wavetableToggle->setToggleState(true, juce::sendNotificationSync);
    require(wavetablePosition->isVisible() && !pulseWidthControl->isVisible()
            && !engine->isVisible() && !waveform->isVisible()
            && !engine->isEnabled() && !waveform->isEnabled()
            && synth.getAPVTS().getRawParameterValue("osc1_wavetable")->load() > 0.5f,
            "Wavetable mode must expose position and override legacy selectors");
    wavetablePosition->setValue(0.0, juce::sendNotificationSync);
    const auto firstTableFrame = displayImage(*displays[0]);
    wavetablePosition->setValue(1.0, juce::sendNotificationSync);
    require(displayImage(*displays[0]) != firstTableFrame,
            "Wavetable display must follow the actual selected frame");
    set(synth, "osc1_wavetable", 0.0f);
    require(!wavetablePosition->isVisible() && !pulseWidthControl->isVisible()
            && engine->isVisible() && engine->isEnabled() && waveform->isVisible(),
            "Host automation must restore legacy controls when wavetable is disabled");
    require(!pulseWidthControl->isEnabled(), "Pulse width must be inactive for nonsquare waves");
    const auto analogSine = displayImage(*displays[0]);
    waveform->setSelectedItemIndex(1, juce::sendNotificationSync);
    const auto analogSaw = displayImage(*displays[0]);
    require(analogSaw != analogSine, "Waveform display must update when the waveform changes");
    waveform->setSelectedItemIndex(0, juce::sendNotificationSync);
    engine->setSelectedItemIndex(1, juce::sendNotificationSync);
    require(!waveform->isVisible() && !waveform->isEnabled(),
            "Waveform must be hidden and disabled for Harmonic mode");
    const auto harmonic = displayImage(*displays[0]);
    require(harmonic != analogSine, "Waveform display must update for Harmonic mode");
    engine->setSelectedItemIndex(2, juce::sendNotificationSync);
    require(waveform->isVisible() && waveform->isEnabled(),
            "Waveform must be visible and enabled for Texture A mode");
    const auto textureA = displayImage(*displays[0]);
    require(textureA != analogSine && textureA != harmonic,
            "Waveform display must show the experimental Texture A shape");
    engine->setSelectedItemIndex(3, juce::sendNotificationSync);
    require(!waveform->isVisible() && !waveform->isEnabled(),
            "Waveform must be hidden and disabled for Texture B mode");
    const auto textureB = displayImage(*displays[0]);
    require(textureB != analogSine && textureB != harmonic && textureB != textureA,
            "Waveform display must show the experimental Texture B shape");
    engine->setSelectedItemIndex(0, juce::sendNotificationSync);
    require(waveform->isVisible() && waveform->isEnabled(),
            "Waveform must be visible and enabled for Analog mode");
    waveform->setSelectedItemIndex(2, juce::sendNotificationSync);
    require(pulseWidthControl->isVisible() && pulseWidthControl->isEnabled(),
            "Pulse width must be visible and active for square waves");
    engine->setSelectedItemIndex(1, juce::sendNotificationSync);
    require(!pulseWidthControl->isVisible() && !pulseWidthControl->isEnabled(),
            "Pulse width must be hidden and inactive for non-waveform engines");

    auto* logo = dynamic_cast<juce::Button*>(findComponent(*editor, "about"));
    require(logo != nullptr && logo->isEnabled(), "Logo must be an enabled button");
    checkLayout(*logo, "about");

    auto* mixTab = dynamic_cast<juce::Button*>(findComponent(*editor, "tab_mix"));
    require(mixTab != nullptr && !displays[3]->isVisible(),
            "The legacy oscillator must not occupy the OSC page");
    mixTab->onClick();
    set(synth, "osc4_engine", 0.0f);
    set(synth, "osc4_type", 2.0f);
    require(displays[3]->isVisible() && findComponent(*editor, "osc4_engine")->isVisible()
            && findComponent(*editor, "osc4_type")->isVisible()
            && findComponent(*editor, "osc4_detune")->isVisible()
            && findComponent(*editor, "osc4_level")->isVisible()
            && findComponent(*editor, "osc4_pan")->isVisible()
            && findComponent(*editor, "osc4_pulse_width")->isVisible(),
            "The legacy oscillator controls must remain editable on MIX");

    auto* fxTab = dynamic_cast<juce::Button*>(findComponent(*editor, "tab_fx"));
    auto* fxMix = dynamic_cast<juce::Slider*>(findComponent(*editor, "fx_delay_mix"));
    auto* presetTab = dynamic_cast<juce::Button*>(findComponent(*editor, "tab_presets"));
    auto* presetFilter = dynamic_cast<juce::ComboBox*>(findComponent(*editor, "preset_family_filter"));
    auto* presetSearch = dynamic_cast<juce::TextEditor*>(findComponent(*editor, "preset_search"));
    auto* presetList = dynamic_cast<juce::ComboBox*>(findComponent(*editor, "preset_browser"));
    require(fxTab != nullptr && fxMix != nullptr && presetTab != nullptr
            && presetFilter != nullptr && presetSearch != nullptr && presetList != nullptr,
            "Functional FX and factory browser controls must exist");
    fxTab->onClick();
    require(fxMix->isVisible(), "FX tab must reveal its controls");
    require(master->isVisible() && masterMeter->isVisible(),
            "Master volume and meter must remain visible on the FX page");
    auto* matrixTab = dynamic_cast<juce::Button*>(findComponent(*editor, "tab_matrix"));
    require(matrixTab != nullptr, "Modulation page must exist");
    matrixTab->onClick();
    require(master->isVisible() && masterMeter->isVisible(),
            "Master volume and meter must remain visible on the modulation page");
    auto* routeSource = dynamic_cast<juce::ComboBox*>(findComponent(*editor, "mod_route1_source"));
    auto* routeDestination = dynamic_cast<juce::ComboBox*>(findComponent(*editor, "mod_route1_destination"));
    auto* routeDepth = dynamic_cast<juce::Slider*>(findComponent(*editor, "mod_route1_depth"));
    auto* routeAux = dynamic_cast<juce::ComboBox*>(findComponent(*editor, "mod_route1_aux_destination"));
    require(routeSource != nullptr && routeDestination != nullptr && routeDepth != nullptr && routeAux != nullptr
            && routeSource->isVisible() && routeDestination->isVisible()
            && routeDepth->isVisible() && routeAux->isVisible(),
            "Modulation route source, destination and depth controls must be visible");
    visibleControls.clear();
    for (int i = 1; i <= coresynth::modulation::routeCount; ++i)
        for (const auto* suffix : { "_source", "_destination", "_aux_destination", "_macro_source", "_depth" })
        {
            const auto id = "mod_route" + juce::String(i) + suffix;
            auto* control = findComponent(*editor, id);
            require(control != nullptr && control->isVisible(), "Modulation controls must be visible");
            checkLayout(*control, id);
        }
    require(lfoRate->isVisible() && lfoRate->getX() == 38,
            "LFO controls must return to the modulation page layout");
    for (int i = 1; i <= coresynth::modulation::macroCount; ++i)
    {
        const auto id = "macro" + juce::String(i);
        auto* macro = findComponent(*editor, id);
        require(macro != nullptr && macro->isVisible(), "Macro controls must be visible");
        checkLayout(*macro, id);
    }
    routeSource->setSelectedItemIndex(6, juce::sendNotificationSync);
    require(synth.getAPVTS().getRawParameterValue("mod_route1_source")->load() == 0.0f
            && synth.getAPVTS().getRawParameterValue("mod_route1_extra_source")->load() == 3.0f,
            "New route sources must use the extra-source parameter");
    routeSource->setSelectedItemIndex(3, juce::sendNotificationSync);
    require(synth.getAPVTS().getRawParameterValue("mod_route1_extra_source")->load() == 0.0f,
            "Choosing a legacy source must clear the extra source");
    routeDestination->setSelectedItemIndex(1, juce::sendNotificationSync);
    routeAux->setSelectedItemIndex(2, juce::sendNotificationSync);
    auto* routeMacro = dynamic_cast<juce::ComboBox*>(findComponent(*editor, "mod_route1_macro_source"));
    require(routeMacro != nullptr, "Macro source selector must exist");
    routeMacro->setSelectedItemIndex(1, juce::sendNotificationSync);
    require(!routeSource->isEnabled()
            && std::abs(synth.getAPVTS().getRawParameterValue("mod_route1_macro_source")->load() - 1.0f) < 0.001f,
            "Selecting a macro must override and disable the legacy source selector");
    routeMacro->setSelectedItemIndex(0, juce::sendNotificationSync);
    require(routeSource->isEnabled(), "Legacy source selector must reactivate when macro is disabled");
    routeDepth->setValue(-0.5, juce::sendNotificationSync);
    require(synth.getAPVTS().getRawParameterValue("mod_route1_source")->load() == 3.0f
            && synth.getAPVTS().getRawParameterValue("mod_route1_destination")->load() == 1.0f
            && std::abs(synth.getAPVTS().getRawParameterValue("mod_route1_aux_destination")->load() - 2.0f) < 0.001f
            && std::abs(synth.getAPVTS().getRawParameterValue("mod_route1_depth")->load() + 0.5f) < 0.001f,
            "Modulation route UI must update its host parameters");
    auto* modTab = dynamic_cast<juce::Button*>(findComponent(*editor, "tab_mod"));
    require(modTab != nullptr, "MOD page must exist");
    modTab->onClick();
    require(!routeSource->isVisible(), "Matrix controls must hide on the MOD page");
    visibleControls.clear();
    for (const auto* id : { "lfo_rate", "lfo_depth", "lfo_shape", "lfo_sync", "lfo_division", "lfo1_display",
                            "lfo2_rate", "lfo2_shape", "lfo2_sync", "lfo2_division", "lfo2_display",
                            "lfo3_rate", "lfo3_shape", "lfo3_sync", "lfo3_division", "lfo3_display",
                            "menv1_attack", "menv1_decay", "menv1_sustain", "menv1_release", "menv1_display",
                            "menv2_attack", "menv2_decay", "menv2_sustain", "menv2_release", "menv2_display" })
    {
        auto* control = findComponent(*editor, id);
        require(control != nullptr && control->isVisible(),
                ("MOD control must be visible: " + juce::String(id)).toStdString().c_str());
        checkLayout(*control, id);
    }
    auto* lfo2Sync = dynamic_cast<juce::Button*>(findComponent(*editor, "lfo2_sync"));
    require(lfo2Sync != nullptr, "LFO 2 sync must be a button");
    lfo2Sync->setToggleState(true, juce::sendNotificationSync);
    require(synth.getAPVTS().getRawParameterValue("lfo2_sync")->load() >= 0.5f,
            "LFO sync button must update its host parameter");
    lfo2Sync->setToggleState(false, juce::sendNotificationSync);
    matrixTab->onClick();
    require(findComponent(*editor, "lfo_shape")->isVisible() == false
            && findComponent(*editor, "lfo2_rate")->isVisible() == false,
            "MOD-only LFO controls must not appear on the matrix page");
    auto* modularTab = dynamic_cast<juce::Button*>(findComponent(*editor, "tab_modular"));
    require(modularTab != nullptr, "MODULAR page must exist");
    modularTab->onClick();
    require(!routeSource->isVisible() && master->isVisible(),
            "MODULAR page must hide matrix controls and keep the master volume");
    visibleControls.clear();
    {
        auto haloIds = coresynth::modulation::haloParameterIds();
        for (const auto* performanceId : { "halo_direction", "halo_swing", "halo_ratchet", "halo_probability" })
            haloIds.removeString(performanceId);
        haloIds.add("halo_display");
        for (const auto& id : haloIds)
        {
            auto* control = findComponent(*editor, id);
            require(control != nullptr && control->isVisible(),
                    ("HALO-16 control must be visible: " + id).toStdString().c_str());
            checkLayout(*control, id);
        }
        auto* level = dynamic_cast<juce::Slider*>(findComponent(*editor, "halo_v5"));
        require(level != nullptr, "HALO level must be a knob");
        level->setValue(0.9, juce::sendNotificationSync);
        require(std::abs(synth.getAPVTS().getRawParameterValue("halo_v5")->load() - 0.9f) < 0.001f,
                "HALO level knob must update its parameter");
        auto* mode = dynamic_cast<juce::ComboBox*>(findComponent(*editor, "halo_mode"));
        require(mode != nullptr, "HALO mode must be a selector");
        mode->setSelectedItemIndex(2, juce::sendNotificationSync);
        require(synth.getAPVTS().getRawParameterValue("halo_mode")->load() == 2.0f,
                "HALO mode selector must update its parameter");
    }
    matrixTab->onClick();
    require(!findComponent(*editor, "halo_v1")->isVisible() && !findComponent(*editor, "halo_display")->isVisible(),
            "HALO-16 controls must only appear on the MODULAR page");
    auto* spectralTab = dynamic_cast<juce::Button*>(findComponent(*editor, "tab_spectral"));
    require(spectralTab != nullptr, "Spectral page must exist");
    spectralTab->onClick();
    auto* spectralBlur = dynamic_cast<juce::Slider*>(findComponent(*editor, "spectral_blur"));
    auto* spectralShift = dynamic_cast<juce::Slider*>(findComponent(*editor, "spectral_shift"));
    auto* spectralMix = dynamic_cast<juce::Slider*>(findComponent(*editor, "spectral_mix"));
    auto* spectralFreeze = dynamic_cast<juce::ComboBox*>(findComponent(*editor, "spectral_freeze"));
    require(spectralBlur != nullptr && spectralBlur->isVisible()
            && spectralShift != nullptr && spectralShift->isVisible()
            && spectralMix != nullptr && spectralMix->isVisible()
            && spectralFreeze != nullptr && spectralFreeze->isVisible(),
            "Spectral page must show all STFT controls");
    checkLayout(*spectralBlur, "spectral_blur");
    checkLayout(*spectralShift, "spectral_shift");
    checkLayout(*spectralMix, "spectral_mix");
    spectralBlur->setValue(0.35, juce::sendNotificationSync);
    spectralShift->setValue(7.0, juce::sendNotificationSync);
    spectralMix->setValue(0.8, juce::sendNotificationSync);
    spectralFreeze->setSelectedItemIndex(1, juce::sendNotificationSync);
    require(std::abs(synth.getAPVTS().getRawParameterValue("spectral_blur")->load() - 0.35f) < 0.01f
            && std::abs(synth.getAPVTS().getRawParameterValue("spectral_shift")->load() - 7.0f) < 0.1f
            && std::abs(synth.getAPVTS().getRawParameterValue("spectral_mix")->load() - 0.8f) < 0.01f
            && synth.getAPVTS().getRawParameterValue("spectral_freeze")->load() == 1.0f,
            "Spectral controls must update their host parameters");
    matrixTab->onClick();
    require(!spectralBlur->isVisible() && !spectralFreeze->isVisible(),
            "Spectral controls must only appear on the Spectral page");
    auto* performanceTab = dynamic_cast<juce::Button*>(findComponent(*editor, "tab_perform"));
    require(performanceTab != nullptr, "Performance page must exist");
    performanceTab->onClick();
    for (const auto* id : { "halo_swing", "halo_ratchet", "halo_probability", "halo_direction", "halo_display" })
    {
        auto* control = findComponent(*editor, id);
        require(control != nullptr && control->isVisible(),
                (juce::String("Performance control must be visible: ") + id).toStdString().c_str());
    }
    auto* direction = dynamic_cast<juce::ComboBox*>(findComponent(*editor, "halo_direction"));
    auto* ratchet = dynamic_cast<juce::Slider*>(findComponent(*editor, "halo_ratchet"));
    require(direction != nullptr && ratchet != nullptr, "Performance direction and ratchet controls must exist");
    direction->setSelectedItemIndex(2, juce::sendNotificationSync);
    ratchet->setValue(4.0, juce::sendNotificationSync);
    require(synth.getAPVTS().getRawParameterValue("halo_direction")->load() == 2.0f
            && synth.getAPVTS().getRawParameterValue("halo_ratchet")->load() == 4.0f,
            "Performance controls must update their host parameters");
    matrixTab->onClick();
    require(!findComponent(*editor, "halo_direction")->isVisible(),
            "Performance controls must hide outside the Performance page");

    auto* globalTab = dynamic_cast<juce::Button*>(findComponent(*editor, "tab_global"));
    require(globalTab != nullptr, "Global page must exist");
    globalTab->onClick();
    require(envelopeAttack->isVisible() && envelopeAttack->getX() == 125,
            "Envelope controls must return to the global page layout");
    presetTab->onClick();
    require(presetFilter->isVisible() && presetSearch->isVisible() && presetList->isVisible(),
            "Preset tab must reveal its browser and filters");
    require(master->isVisible() && masterMeter->isVisible(),
            "Master volume and meter must remain visible on the preset page");
    presetFilter->setSelectedId(2, juce::sendNotificationSync);
    require(presetList->getNumItems() > 0 && presetList->getNumItems() < 200,
            "Preset family filter must narrow the factory list");
    presetSearch->setText("basement", true);
    presetSearch->onTextChange();
    require(presetList->getNumItems() == 1, "Preset search must narrow results by name");
    presetList->setSelectedId(1, juce::sendNotificationSync);
    require(synth.getAPVTS().getRawParameterValue("cutoff1")->load() > 0.0f,
            "Choosing a preset must load values into the processor");

    auto* rackTab = dynamic_cast<juce::Button*>(findComponent(*editor, "tab_rack"));
    require(rackTab != nullptr, "Rack page must exist");
    rackTab->onClick();
#if defined(CORE_SYNTH_TESTING)
    auto* rackError = findComponent(*editor, "rack_preparation_error");
    require(rackError != nullptr && !rackError->isVisible(), "Rack error must initially be hidden");
    CORESynthStateRestoreTestAccess::prepareRack(synth, 0);
    require(synth.hasRackPreparationError(), "Processor must expose rack preparation errors");
    auto* synthEditor = dynamic_cast<CORESynthAudioProcessorEditor*>(editor.get());
    require(synthEditor != nullptr, "Rack editor must have the expected type");
    CORESynthEditorTestAccess::refreshRackStatus(*synthEditor);
    require(rackError->isVisible(), "Rack preparation error must be visible");
    fxTab->onClick();
    require(rackError->isVisible(), "Rack error must remain visible on other pages");
    CORESynthStateRestoreTestAccess::prepareRack(synth, 48000);
    CORESynthEditorTestAccess::refreshRackStatus(*synthEditor);
    require(!synth.hasRackPreparationError() && !rackError->isVisible(),
            "Successful preparation must clear the visible error");
    rackTab->onClick();
#endif
    visibleControls.clear();
    for (const auto* id : { "rack_enabled", "rack_input", "rack_output", "rack_mix" })
    {
        auto* component = findComponent(*editor, id);
        require(component != nullptr && component->isVisible(), "Rack master control must be visible");
        checkLayout(*component, id);
    }
    for (int i = 1; i <= 8; ++i)
    {
        const auto prefix = "rack" + juce::String(i) + "_";
        for (const auto* suffix : { "type", "enabled", "position", "up", "down" })
        {
            auto* component = findComponent(*editor, prefix + suffix);
            require(component != nullptr && component->isVisible(), "Rack slot control must be visible");
            checkLayout(*component, prefix + suffix);
        }
        for (const auto* suffix : { "mix", "drive", "bias", "time", "feedback", "gain_db", "dc_cutoff",
                                    "filter_frequency", "filter_q" })
        {
            auto* component = findComponent(*editor, prefix + suffix);
            require(component != nullptr && !component->isVisible(), "Empty slot effect controls must be hidden");
        }
    }
    auto* rackType = dynamic_cast<juce::ComboBox*>(findComponent(*editor, "rack1_type"));
    auto* rackOn = dynamic_cast<juce::Button*>(findComponent(*editor, "rack1_enabled"));
    auto* rackPosition = dynamic_cast<juce::Slider*>(findComponent(*editor, "rack1_position"));
    auto* thirdPosition = dynamic_cast<juce::Slider*>(findComponent(*editor, "rack3_position"));
    require(rackType && rackOn && rackPosition && rackType->getNumItems() == 11,
            "Rack must expose only implemented effects");
    juce::Label* thirdPositionText = nullptr;
    if (thirdPosition != nullptr)
        for (auto* child : thirdPosition->getChildren())
            if (auto* label = dynamic_cast<juce::Label*>(child))
                thirdPositionText = label;
    require(thirdPositionText != nullptr && thirdPositionText->getText() == "3",
            "Default slot order must display one-based ranks");
    require(rackOn->getButtonText() == "OFF", "Disabled slot must display OFF");
    rackType->setSelectedId(3, juce::sendNotificationSync);
    require(std::abs(synth.getAPVTS().getRawParameterValue("rack1_type")->load() - 2) < 0.001f,
            "Rack selector must update parameter");
    const auto rackControlVisible = [&editor](const char* suffix)
    {
        auto* component = findComponent(*editor, "rack1_" + juce::String(suffix));
        require(component != nullptr, "Rack effect control missing");
        return component->isVisible();
    };
    rackType->setSelectedId(4, juce::sendNotificationSync);
    require(rackControlVisible("gain_db") && rackControlVisible("mix")
            && !rackControlVisible("dc_cutoff") && !rackControlVisible("time"),
            "Gain must show only its controls");
    auto* gainControl = dynamic_cast<juce::Slider*>(findComponent(*editor, "rack1_gain_db"));
    require(gainControl != nullptr, "Gain control missing");
    gainControl->setValue(12, juce::sendNotificationSync);
    require(std::abs(synth.getAPVTS().getRawParameterValue("rack1_gain_db")->load() - 12) < 0.001f,
            "Gain control must update host parameter");
    rackType->setSelectedId(5, juce::sendNotificationSync);
    require(rackControlVisible("dc_cutoff") && rackControlVisible("mix")
            && !rackControlVisible("gain_db") && !rackControlVisible("drive"),
            "DC remover must show only its controls");
    auto* dcControl = dynamic_cast<juce::Slider*>(findComponent(*editor, "rack1_dc_cutoff"));
    require(dcControl != nullptr, "DC cutoff control missing");
    dcControl->setValue(22, juce::sendNotificationSync);
    require(std::abs(synth.getAPVTS().getRawParameterValue("rack1_dc_cutoff")->load() - 22) < 0.001f,
            "DC control must update host parameter");
    const auto rackBaseControls = visibleControls;
    for (int typeId = 6; typeId <= 9; ++typeId)
    {
        visibleControls = rackBaseControls;
        rackType->setSelectedId(typeId, juce::sendNotificationSync);
        require(rackControlVisible("mix") && rackControlVisible("filter_frequency")
                && rackControlVisible("filter_q") && !rackControlVisible("gain_db")
                && !rackControlVisible("dc_cutoff") && !rackControlVisible("time")
                && !rackControlVisible("drive"), "Filter-specific GUI visibility");
        checkLayout(*findComponent(*editor, "rack1_filter_frequency"), "rack1_filter_frequency");
        checkLayout(*findComponent(*editor, "rack1_filter_q"), "rack1_filter_q");
    }
    auto* filterFrequency = dynamic_cast<juce::Slider*>(findComponent(*editor, "rack1_filter_frequency"));
    auto* filterQ = dynamic_cast<juce::Slider*>(findComponent(*editor, "rack1_filter_q"));
    require(filterFrequency && filterQ && filterFrequency->getTextValueSuffix() == " Hz"
            && filterFrequency->getTextFromValue(1000) == "1000 Hz"
            && filterQ->getTextFromValue(0.70710678) == "0.71",
            "Filter GUI units");
    filterFrequency->setValue(2345, juce::sendNotificationSync);
    filterQ->setValue(2, juce::sendNotificationSync);
    require(std::abs(synth.getAPVTS().getRawParameterValue("rack1_filter_frequency")->load() - 2345) < 0.01f
            && std::abs(synth.getAPVTS().getRawParameterValue("rack1_filter_q")->load() - 2) < 0.001f,
            "Filter GUI must update parameters");
    visibleControls = rackBaseControls;
    rackType->setSelectedId(10, juce::sendNotificationSync);
    for (int band = 1; band <= 3; ++band)
        for (const auto* field : { "frequency", "q", "gain" })
        {
            const auto id = "rack1_eq" + juce::String(band) + "_" + field;
            auto* control = findComponent(*editor, id);
            require(control && control->isVisible(), "Parametric EQ control missing");
            checkLayout(*control, id);
        }
    require(!rackControlVisible("graphic1_gain") && !rackControlVisible("filter_q"),
            "Parametric EQ must hide other controls");
    auto* eqGain = dynamic_cast<juce::Slider*>(findComponent(*editor, "rack1_eq2_gain"));
    eqGain->setValue(8, juce::sendNotificationSync);
    require(std::abs(synth.getAPVTS().getRawParameterValue("rack1_eq2_gain")->load() - 8) < 0.001f,
            "Parametric EQ control must update host");
    auto* editEq1 = dynamic_cast<juce::Button*>(findComponent(*editor, "rack1_eq_edit"));
    require(editEq1 && editEq1->isVisible() && editEq1->getToggleState(),
            "First parametric EQ must be selected for editing");
    set(synth, "rack2_type", 10);
    auto* simultaneousGraphic = findComponent(*editor, "rack2_graphic5_gain");
    require(simultaneousGraphic && simultaneousGraphic->isVisible() && rackControlVisible("eq2_gain"),
            "Parametric detail and another slot's graphic EQ must be visible together");
    checkLayout(*simultaneousGraphic, "rack2_graphic5_gain");
    for (int band = 1; band <= 3; ++band)
        for (const auto* field : { "frequency", "q", "gain" })
        {
            const auto id = "rack1_eq" + juce::String(band) + "_" + field;
            auto* slider = dynamic_cast<juce::Slider*>(findComponent(*editor, id));
            const auto value = juce::String(field) == "frequency" ? 20000.0
                             : juce::String(field) == "q" ? 10.0 : -24.0;
            set(synth, id.toRawUTF8(), static_cast<float>(value));
            juce::Label* textBox = nullptr;
            for (auto* child : slider->getChildren())
                if (auto* label = dynamic_cast<juce::Label*>(child))
                    textBox = label;
            require(textBox && textBox->isEditable()
                    && textBox->getText() == slider->getTextFromValue(value)
                    && textBox->getFont().getStringWidthFloat(textBox->getText())
                        <= static_cast<float>(textBox->getBorderSize().subtractedFrom(textBox->getLocalBounds()).getWidth()),
                    "EQ value must be editable and fit without ellipsis");
        }
    auto* frequency = dynamic_cast<juce::Slider*>(findComponent(*editor, "rack1_eq1_frequency"));
    juce::Label* frequencyText = nullptr;
    for (auto* child : frequency->getChildren())
        if (auto* label = dynamic_cast<juce::Label*>(child))
            frequencyText = label;
    require(frequencyText != nullptr, "Frequency text box must exist");
    frequencyText->showEditor();
    auto* textEditor = frequencyText->getCurrentTextEditor();
    require(textEditor && textEditor->getWantsKeyboardFocus(), "EQ text entry must accept keyboard focus");
    set(synth, "rack2_graphic5_gain", 5);
    require(frequencyText->getCurrentTextEditor() == textEditor, "Unrelated automation must not close EQ entry");
    textEditor->setText("12345");
    frequencyText->hideEditor(false);
    require(std::abs(synth.getAPVTS().getRawParameterValue("rack1_eq1_frequency")->load() - 12345) < 0.1f,
            "Typed EQ frequency must update its host parameter");
    set(synth, "rack3_type", 9);
    auto* editEq3 = dynamic_cast<juce::Button*>(findComponent(*editor, "rack3_eq_edit"));
    require(editEq3 && editEq3->isVisible() && !editEq3->getToggleState(),
            "Another parametric EQ must offer a selection button");
    editEq3->onClick();
    require(editEq3->getToggleState() && !rackControlVisible("eq2_gain")
            && findComponent(*editor, "rack3_eq2_gain")->isVisible()
            && simultaneousGraphic->isVisible(), "EQ selection must preserve the graphic slot");
    set(synth, "rack3_type", 0);
    require(editEq1->getToggleState() && rackControlVisible("eq2_gain"),
            "Removing the selected EQ must select a remaining one");
    editor->setSize(1280, 800);
    require(rackControlVisible("eq2_gain") && simultaneousGraphic->isVisible()
            && editor->getLocalBounds().contains(findComponent(*editor, "rack1_eq3_gain")->getBounds()),
            "EQ controls must remain accessible when the editor is resized");
    editor->setSize(1160, 720);
    juce::MemoryBlock eqGuiState;
    synth.getStateInformation(eqGuiState);
    set(synth, "rack1_type", 0);
    require(!rackControlVisible("eq2_gain"), "EQ details must hide when its type changes");
    restore(synth, eqGuiState);
    require(rackControlVisible("eq2_gain") && simultaneousGraphic->isVisible()
            && std::abs(synth.getAPVTS().getRawParameterValue("rack1_eq1_frequency")->load() - 12345) < 0.1f,
            "Restored EQ state must restore the editable detail and value");
    set(synth, "rack2_type", 0);
    visibleControls = rackBaseControls;
    rackType->setSelectedId(11, juce::sendNotificationSync);
    for (int band = 1; band <= 5; ++band)
    {
        const auto id = "rack1_graphic" + juce::String(band) + "_gain";
        auto* control = findComponent(*editor, id);
        require(control && control->isVisible(), "Graphic EQ control missing");
        checkLayout(*control, id);
    }
    require(!rackControlVisible("eq2_gain"), "Graphic EQ must hide parametric controls");
    auto* graphicGain = dynamic_cast<juce::Slider*>(findComponent(*editor, "rack1_graphic3_gain"));
    graphicGain->setValue(-8, juce::sendNotificationSync);
    require(std::abs(synth.getAPVTS().getRawParameterValue("rack1_graphic3_gain")->load() + 8) < 0.001f,
            "Graphic EQ control must update host");
    rackType->setSelectedId(9, juce::sendNotificationSync);
#if defined(CORE_SYNTH_TESTING)
    CORESynthStateRestoreTestAccess::prepareRack(synth, 7999);
    CORESynthEditorTestAccess::refreshRackStatus(*synthEditor);
    require(rackError->isVisible() && synth.hasRackPreparationError(),
            "Unsupported filter rate must display rack error");
    CORESynthStateRestoreTestAccess::prepareRack(synth, 48000);
    CORESynthEditorTestAccess::refreshRackStatus(*synthEditor);
    require(!rackError->isVisible(), "Valid filter rate must clear rack error");
#endif
    visibleControls = rackBaseControls;
    rackType->setSelectedId(3, juce::sendNotificationSync);
    require(rackControlVisible("mix") && rackControlVisible("time") && rackControlVisible("feedback")
            && !rackControlVisible("drive") && !rackControlVisible("bias"),
            "Delay must show only its working controls");
    for (const auto* suffix : { "mix", "time", "feedback" })
        checkLayout(*findComponent(*editor, "rack1_" + juce::String(suffix)), "rack1_" + juce::String(suffix));
    set(synth, "rack1_time", 432);
    set(synth, "rack1_type", 1);
    require(rackType->getSelectedId() == 2, "Rack selector must follow automation");
    require(rackControlVisible("mix") && rackControlVisible("drive") && rackControlVisible("bias")
            && !rackControlVisible("time") && !rackControlVisible("feedback"),
            "Saturator must show only its working controls");
    fxTab->onClick();
    require(!rackControlVisible("mix") && !rackControlVisible("drive"),
            "Rack effect controls must hide on other pages");
    rackTab->onClick();
    require(rackControlVisible("mix") && rackControlVisible("drive") && !rackControlVisible("time"),
            "Returning to the rack must retain effect-specific visibility");
    juce::MemoryBlock rackGuiState;
    synth.getStateInformation(rackGuiState);
    set(synth, "rack1_type", 2);
    require(rackControlVisible("time") && !rackControlVisible("drive")
            && std::abs(synth.getAPVTS().getRawParameterValue("rack1_time")->load() - 432) < 0.001f,
            "Switching effects must retain parameter values");
    restore(synth, rackGuiState);
    require(rackControlVisible("drive") && !rackControlVisible("time"),
            "State restore must update effect-specific controls");
    synth.loadFactoryPreset(0);
    require(!rackControlVisible("mix") && !rackControlVisible("drive") && !rackControlVisible("time"),
            "Preset reset must hide empty slot controls");
    set(synth, "rack1_type", 25);
    require(!rackControlVisible("mix") && !rackControlVisible("drive") && !rackControlVisible("time")
            && rackType->getText().contains("Unavailable"),
            "Unavailable automated types must not show fake effect controls");
    set(synth, "rack1_type", 1);
    rackOn->setToggleState(true, juce::sendNotificationSync);
    require(synth.getAPVTS().getRawParameterValue("rack1_enabled")->load() > 0.5f,
            "Rack slot enable must update parameter");
    require(rackOn->getButtonText() == "ON", "Enabled slot must display ON");
    rackPosition->setValue(7, juce::sendNotificationSync);
    require(std::abs(synth.getAPVTS().getRawParameterValue("rack1_position")->load() - 7) < 0.001f,
            "Rack order control must update parameter");
    for (int i = 1; i <= 8; ++i)
        set(synth, ("rack" + juce::String(i) + "_position").toRawUTF8(), static_cast<float>(i - 1));
    auto* moveDown = dynamic_cast<juce::Button*>(findComponent(*editor, "rack1_down"));
    require(moveDown != nullptr && moveDown->onClick, "Rack move control must exist");
    moveDown->onClick();
    require(std::abs(synth.getAPVTS().getRawParameterValue("rack1_position")->load() - 1) < 0.001f
            && std::abs(synth.getAPVTS().getRawParameterValue("rack2_position")->load()) < 0.001f,
            "Moving a slot must reorder without changing its identity");

    init(synth, 48000.0);
    set(synth, "sub_level", 0.0f);
    set(synth, "noise_level", 0.0f);
    auto* oscTab = dynamic_cast<juce::Button*>(findComponent(*editor, "tab_osc"));
    auto* level = dynamic_cast<juce::Slider*>(findComponent(*editor, "osc1_level"));
    auto* pulseWidth = dynamic_cast<juce::Slider*>(findComponent(*editor, "osc1_pulse_width"));
    require(oscTab != nullptr && level != nullptr && pulseWidth != nullptr,
            "OSC page and oscillator controls must exist");
    oscTab->onClick();
    set(synth, "osc1_type", 2.0f);
    require(level->isVisible() && pulseWidth->isVisible(),
            "Oscillator level and pulse-width controls must exist on the OSC page");
    level->setValue(0.0, juce::sendNotificationSync);
    const auto silent = render(synth, 7200, 69, 1.0f, 500);
    require(rms(silent, 0, 7200) < 0.000001f, "Zero oscillator level must produce silence");
    level->setValue(1.0, juce::sendNotificationSync);
    const auto audible = render(synth, 4800, 69, 1.0f);
    require(rms(audible, 3000, 4800) > 0.01f, "Oscillator level control must affect audio");
}

void benchmarkRackEQ()
{
    constexpr double rate = 48000.0;
    constexpr int blockSize = 256, warmup = 100, measured = 600;
    CORESynthAudioProcessor synth;
    auto& params = synth.getAPVTS();
    set(synth, "rack_enabled", 1);
    for (std::size_t slot = 0; slot < 8; ++slot)
        set(synth, coresynth::effects::slotParameterId(slot, "enabled").toRawUTF8(), 1);
    std::array<float, blockSize> left {}, right {};
    for (int type : {9, 10})
        for (bool automated : {false, true})
        {
            std::vector<std::pair<juce::RangedAudioParameter*, std::array<float, 2>>> changes;
            for (std::size_t slot = 0; slot < 8; ++slot)
            {
                set(synth, coresynth::effects::slotParameterId(slot, "type").toRawUTF8(), static_cast<float>(type));
                const auto add = [&](const juce::String& id, float first, float second)
                {
                    auto* parameter = params.getParameter(id);
                    require(parameter != nullptr, "Benchmark parameter missing");
                    changes.push_back({parameter, {first, second}});
                };
                if (type == 9)
                    for (int band = 0; band < 3; ++band)
                    {
                        const float centre = std::array<float, 3> {200, 1000, 3000}[static_cast<std::size_t>(band)];
                        add(coresynth::effects::eqParameterId(slot, band, "frequency"), centre * 0.8f, centre * 1.2f);
                        add(coresynth::effects::eqParameterId(slot, band, "q"), 0.8f, 1.2f);
                        add(coresynth::effects::eqParameterId(slot, band, "gain"), -2, 2);
                    }
                else
                    for (int band = 0; band < 5; ++band)
                        add(coresynth::effects::eqParameterId(slot, band, "gain", true), -2, 2);
            }
            const auto update = [&](int phase)
            {
                for (const auto& change : changes)
                    change.first->setValueNotifyingHost(change.first->convertTo0to1(change.second[static_cast<std::size_t>(phase)]));
            };
            update(0);
            coresynth::effects::EffectsRackIntegration rack(params);
            rack.prepare(rate);
            require(!rack.hasPreparationError(), "Benchmark rack preparation");
            std::vector<double> timings;
            timings.reserve(measured);
            double checksum = 0;
            for (int block = 0; block < warmup + measured; ++block)
            {
                if (automated)
                    update(block % 2);
                for (int n = 0; n < blockSize; ++n)
                {
                    left[static_cast<std::size_t>(n)] = 0.02f * std::sin(static_cast<float>(block * blockSize + n) * 0.07f);
                    right[static_cast<std::size_t>(n)] = -0.5f * left[static_cast<std::size_t>(n)];
                }
                const auto start = std::chrono::steady_clock::now();
                rack.process(left.data(), right.data(), blockSize);
                const auto end = std::chrono::steady_clock::now();
                if (block >= warmup)
                    timings.push_back(std::chrono::duration<double, std::milli>(end - start).count());
                require(!rack.hasPreparationError() && std::isfinite(left.back()) && std::isfinite(right.back()),
                        "Benchmark rack output invalid");
                checksum += left.back();
            }
            std::sort(timings.begin(), timings.end());
            const auto mean = std::accumulate(timings.begin(), timings.end(), 0.0) / timings.size();
            std::cout << (type == 9 ? "parametric" : "graphic") << (automated ? " automated" : " static")
                      << " mean_ms=" << mean << " p95_ms=" << timings[timings.size() * 95 / 100]
                      << " max_ms=" << timings.back() << " checksum=" << checksum << '\n';
        }
}
}

int main(int argc, char* argv[])
{
    try
    {
        if (argc == 2 && juce::String(argv[1]) == "--granular-benchmark")
        {
            benchmarkGranular();
            return 0;
        }
        if (argc == 2 && juce::String(argv[1]) == "--rack-eq-benchmark")
        {
            benchmarkRackEQ();
            return 0;
        }
        if (argc == 2 && juce::String(argv[1]) == "--gui")
        {
            testEditor();
            std::cout << "CORE//SYNTH editor tests passed\n";
            return 0;
        }
        const auto runTest = [](const char* name, auto&& test)
        {
            std::cout << "[CORE//SYNTH TEST] " << name << std::endl;
            test();
        };
        runTest("testExtendedOscillatorEngineIntegration", testExtendedOscillatorEngineIntegration);
        runTest("testSpectralPluginIntegration", testSpectralPluginIntegration);
        runTest("testSampleIntegration", testSampleIntegration);
        runTest("testGranularIntegration", testGranularIntegration);
        runTest("testWavetableIntegration", testWavetableIntegration);
        runTest("testEnvelope", testEnvelope);
        runTest("testFilterAndVelocity", testFilterAndVelocity);
        runTest("testPitchWheel", testPitchWheel);
        runTest("testSawAntialiasing", testSawAntialiasing);
        runTest("testPulseWidth", testPulseWidth);
        runTest("testAssignableModulationRoute", testAssignableModulationRoute);
        runTest("testHaloModulator", testHaloModulator);
        runTest("testModulationSources", testModulationSources);
        runTest("testSubAndNoiseGenerators", testSubAndNoiseGenerators);
        runTest("testSubAndNoiseModulation", testSubAndNoiseModulation);
        runTest("testSubAndNoiseSimultaneousModulation", testSubAndNoiseSimultaneousModulation);
        runTest("testMacroModulation", testMacroModulation);
        runTest("testMacroParametersAndState", testMacroParametersAndState);
        runTest("testOscillatorUnison", testOscillatorUnison);
        runTest("testMasterOutputMeter", testMasterOutputMeter);
        runTest("testSampleRatesAndState", testSampleRatesAndState);
        runTest("testMixAndEffects", testMixAndEffects);
        runTest("testFactoryPresets", testFactoryPresets);
        std::cout << "CORE//SYNTH tests passed\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
