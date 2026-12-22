#include "PluginProcessor.h"
#include "PluginEditor.h"

CoreDrumachineAudioProcessor::CoreDrumachineAudioProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      parameters(*this, nullptr, "PARAMETERS", {})
{
    formatManager.registerBasicFormats();
    for (int i = 0; i < padCount; ++i) {
        modRates[static_cast<size_t>(i)].store(2.0f);
        modDepths[static_cast<size_t>(i)].store(0.0f);
        modDestinations[static_cast<size_t>(i)].store(0);
        modShapes[static_cast<size_t>(i)].store(0);
        padPitch[static_cast<size_t>(i)].store(0.0f);
        padReverse[static_cast<size_t>(i)].store(false);
        padSampleStart[static_cast<size_t>(i)].store(0.0f);
        padSampleEnd[static_cast<size_t>(i)].store(1.0f);
        for (auto& peak : waveformPeaks[static_cast<size_t>(i)]) peak.store(0.0f);
    }
    for (int lane = 0; lane < laneCount; ++lane) {
        laneLengths[static_cast<size_t>(lane)].store(stepCount);
        for (int step = 0; step < stepCount; ++step) {
            steps[static_cast<size_t>(lane)][static_cast<size_t>(step)].store(false);
            stepProbabilities[static_cast<size_t>(lane)][static_cast<size_t>(step)].store(1.0f);
            stepVelocities[static_cast<size_t>(lane)][static_cast<size_t>(step)].store(1.0f);
        }
    }
    for (int i = 0; i < laneCount; ++i)
        for (int s = 0; s < stepCount; ++s)
            steps[static_cast<size_t>(i)][static_cast<size_t>(s)].store(
                (i == 0 && s % 4 == 0) || (i == 1 && (s == 4 || s == 12)) || (i == 2 && s % 2 == 0));
}

void CoreDrumachineAudioProcessor::prepareToPlay(double sampleRate, int)
{
    currentSampleRate = sampleRate;
    const juce::ScopedLock lock(voiceLock);
    for (size_t i = 0; i < voices.size(); ++i)
        if (sourceSampleRates[i] > 0.0)
            voices[i].increment = sourceSampleRates[i] / currentSampleRate;
    lastSequencerStep = -1;
}
void CoreDrumachineAudioProcessor::releaseResources() {}
bool CoreDrumachineAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo();
}

bool CoreDrumachineAudioProcessor::loadSample(int pad, const juce::File& file)
{
    if (pad < 0 || pad >= padCount || !file.existsAsFile()) return false;
    std::unique_ptr<juce::AudioFormatReader> reader(formatManager.createReaderFor(file));
    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->lengthInSamples > 100000000) return false;
    juce::AudioBuffer<float> loaded(static_cast<int>(juce::jmin<juce::int64>(reader->numChannels, 2)),
                                    static_cast<int>(reader->lengthInSamples));
    reader->read(&loaded, 0, loaded.getNumSamples(), 0, true, true);
    const double loadedSampleRate = reader->sampleRate;
    std::array<float, 64> peaks {};
    const int loadedLength = loaded.getNumSamples();
    const int loadedChannels = loaded.getNumChannels();
    for (int i = 0; i < 64; ++i) {
        const int first = (i * loadedLength) / 64;
        const int last = juce::jmax(first + 1, ((i + 1) * loadedLength) / 64);
        float peak = 0.0f;
        for (int n = first; n < juce::jmin(last, loadedLength); ++n)
            for (int ch = 0; ch < loadedChannels; ++ch)
                peak = juce::jmax(peak, std::abs(loaded.getSample(ch, n)));
        peaks[static_cast<size_t>(i)] = peak;
    }

    juce::AudioBuffer<float> retiredData;
    {
        const juce::ScopedLock lock(voiceLock);
        auto& voice = voices[static_cast<size_t>(pad)];
        retiredData = std::move(voice.data);
        voice.data = std::move(loaded);
        voice.position = 0.0;
        sourceSampleRates[static_cast<size_t>(pad)] = loadedSampleRate;
        voice.increment = loadedSampleRate / currentSampleRate;
        voice.velocity = 1.0f;
        voice.active = false;
        sampleNames[static_cast<size_t>(pad)] = file.getFileName();
        extraState.setProperty("samplePath" + juce::String(pad), file.getFullPathName(), nullptr);
        for (int i = 0; i < 64; ++i)
            waveformPeaks[static_cast<size_t>(pad)][static_cast<size_t>(i)].store(peaks[static_cast<size_t>(i)]);
    }
    juce::ignoreUnused(retiredData);
    return true;
}

juce::String CoreDrumachineAudioProcessor::getSampleName(int pad) const
{
    if (pad < 0 || pad >= padCount) return {};
    const juce::ScopedLock lock(voiceLock);
    return sampleNames[static_cast<size_t>(pad)];
}
std::array<float, 64> CoreDrumachineAudioProcessor::getWaveformPreview(int pad) const
{
    std::array<float, 64> peaks {};
    if (pad < 0 || pad >= padCount) return peaks;
    for (int i = 0; i < 64; ++i)
        peaks[static_cast<size_t>(i)] = waveformPeaks[static_cast<size_t>(pad)][static_cast<size_t>(i)].load();
    return peaks;
}

juce::String CoreDrumachineAudioProcessor::getLibraryFolder() const
{
    const juce::ScopedLock lock(voiceLock);
    return extraState.getProperty("libraryFolder").toString();
}
void CoreDrumachineAudioProcessor::setLibraryFolder(const juce::String& path)
{
    const juce::ScopedLock lock(voiceLock);
    extraState.setProperty("libraryFolder", path, nullptr);
}

void CoreDrumachineAudioProcessor::triggerPad(int pad, float velocity)
{
    if (pad < 0 || pad >= padCount || !voiceLock.tryEnter()) return;
    auto& voice = voices[static_cast<size_t>(pad)];
    if (voice.data.getNumSamples() > 0) {
        const auto i = static_cast<size_t>(pad);
        const int last = voice.data.getNumSamples() - 1;
        const int start = juce::jlimit(0, last, static_cast<int>(std::round(padSampleStart[i].load() * last)));
        const int end = juce::jlimit(start + 1, last, static_cast<int>(std::round(padSampleEnd[i].load() * last)));
        voice.position = padReverse[i].load() ? static_cast<double>(end) : static_cast<double>(start);
        voice.velocity = juce::jlimit(0.0f, 1.0f, velocity);
        voice.active = true;
    }
    voiceLock.exit();
}

void CoreDrumachineAudioProcessor::setStep(int lane, int step, bool enabled)
{
    if (lane >= 0 && lane < laneCount && step >= 0 && step < stepCount)
        steps[static_cast<size_t>(lane)][static_cast<size_t>(step)].store(enabled);
}
bool CoreDrumachineAudioProcessor::getStep(int lane, int step) const
{
    return lane >= 0 && lane < laneCount && step >= 0 && step < stepCount
        && steps[static_cast<size_t>(lane)][static_cast<size_t>(step)].load();
}
void CoreDrumachineAudioProcessor::setStepProbability(int lane, int step, float probability)
{
    if (lane >= 0 && lane < laneCount && step >= 0 && step < stepCount)
        stepProbabilities[static_cast<size_t>(lane)][static_cast<size_t>(step)].store(juce::jlimit(0.0f, 1.0f, probability));
}
float CoreDrumachineAudioProcessor::getStepProbability(int lane, int step) const
{
    return lane >= 0 && lane < laneCount && step >= 0 && step < stepCount
        ? stepProbabilities[static_cast<size_t>(lane)][static_cast<size_t>(step)].load() : 1.0f;
}
void CoreDrumachineAudioProcessor::setStepVelocity(int lane, int step, float velocity)
{
    if (lane >= 0 && lane < laneCount && step >= 0 && step < stepCount)
        stepVelocities[static_cast<size_t>(lane)][static_cast<size_t>(step)].store(juce::jlimit(0.0f, 1.0f, velocity));
}
float CoreDrumachineAudioProcessor::getStepVelocity(int lane, int step) const
{
    return lane >= 0 && lane < laneCount && step >= 0 && step < stepCount
        ? stepVelocities[static_cast<size_t>(lane)][static_cast<size_t>(step)].load() : 1.0f;
}
void CoreDrumachineAudioProcessor::setLaneLength(int lane, int length)
{
    if (lane >= 0 && lane < laneCount)
        laneLengths[static_cast<size_t>(lane)].store(juce::jlimit(1, stepCount, length));
}
int CoreDrumachineAudioProcessor::getLaneLength(int lane) const
{
    return lane >= 0 && lane < laneCount ? laneLengths[static_cast<size_t>(lane)].load() : stepCount;
}
void CoreDrumachineAudioProcessor::setMasterLevel(float level) { masterLevel.store(juce::jlimit(0.0f, 1.5f, level)); }
void CoreDrumachineAudioProcessor::setPadModulation(int pad, float rateHz, float depth, int destination)
{
    if (pad < 0 || pad >= padCount) return;
    const auto i = static_cast<size_t>(pad);
    modRates[i].store(juce::jlimit(0.05f, 20.0f, rateHz));
    modDepths[i].store(juce::jlimit(0.0f, 1.0f, depth));
    modDestinations[i].store(juce::jlimit(0, 2, destination));
}
void CoreDrumachineAudioProcessor::setPadPitch(int pad, float semitones)
{
    if (pad >= 0 && pad < padCount) padPitch[static_cast<size_t>(pad)].store(juce::jlimit(-24.0f, 24.0f, semitones));
}
float CoreDrumachineAudioProcessor::getPadPitch(int pad) const
{
    return pad >= 0 && pad < padCount ? padPitch[static_cast<size_t>(pad)].load() : 0.0f;
}
void CoreDrumachineAudioProcessor::setPadReverse(int pad, bool reversed)
{
    if (pad >= 0 && pad < padCount) padReverse[static_cast<size_t>(pad)].store(reversed);
}
bool CoreDrumachineAudioProcessor::getPadReverse(int pad) const
{
    return pad >= 0 && pad < padCount && padReverse[static_cast<size_t>(pad)].load();
}
void CoreDrumachineAudioProcessor::setPadSampleStart(int pad, float normalized)
{
    if (pad < 0 || pad >= padCount) return;
    const auto i = static_cast<size_t>(pad);
    padSampleStart[i].store(juce::jlimit(0.0f, juce::jmax(0.0f, padSampleEnd[i].load() - 0.01f), normalized));
}
float CoreDrumachineAudioProcessor::getPadSampleStart(int pad) const
{
    return pad >= 0 && pad < padCount ? padSampleStart[static_cast<size_t>(pad)].load() : 0.0f;
}
void CoreDrumachineAudioProcessor::setPadSampleEnd(int pad, float normalized)
{
    if (pad < 0 || pad >= padCount) return;
    const auto i = static_cast<size_t>(pad);
    padSampleEnd[i].store(juce::jlimit(juce::jmin(1.0f, padSampleStart[i].load() + 0.01f), 1.0f, normalized));
}
float CoreDrumachineAudioProcessor::getPadSampleEnd(int pad) const
{
    return pad >= 0 && pad < padCount ? padSampleEnd[static_cast<size_t>(pad)].load() : 1.0f;
}
float CoreDrumachineAudioProcessor::getPadModRate(int pad) const { return pad >= 0 && pad < padCount ? modRates[static_cast<size_t>(pad)].load() : 2.0f; }
void CoreDrumachineAudioProcessor::setPadModShape(int pad, int shape)
{
    if (pad >= 0 && pad < padCount) modShapes[static_cast<size_t>(pad)].store(juce::jlimit(0, 5, shape));
}
int CoreDrumachineAudioProcessor::getPadModShape(int pad) const
{
    return pad >= 0 && pad < padCount ? modShapes[static_cast<size_t>(pad)].load() : 0;
}
float CoreDrumachineAudioProcessor::getPadModDepth(int pad) const { return pad >= 0 && pad < padCount ? modDepths[static_cast<size_t>(pad)].load() : 0.0f; }
int CoreDrumachineAudioProcessor::getPadModDestination(int pad) const { return pad >= 0 && pad < padCount ? modDestinations[static_cast<size_t>(pad)].load() : 0; }

void CoreDrumachineAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    buffer.clear();
    if (auto* playHead = getPlayHead()) {
        if (auto position = playHead->getPosition()) {
            if (position->getIsPlaying() && position->getPpqPosition().hasValue()) {
                const auto ppq = *position->getPpqPosition();
                const juce::int64 absoluteStep = static_cast<juce::int64>(std::floor(std::max(0.0, ppq) * 4.0));
                if (absoluteStep != lastSequencerStep) {
                    const int lanePads[laneCount] = { 0, 2, 6, 8 };
                    for (int lane = 0; lane < laneCount; ++lane) {
                        const int laneLength = getLaneLength(lane);
                        const int laneStep = static_cast<int>(absoluteStep % laneLength);
                        if (!getStep(lane, laneStep)) continue;
                        const float probability = getStepProbability(lane, laneStep);
                        const auto seed = static_cast<std::uint32_t>(absoluteStep * 747796405ULL
                            + static_cast<juce::uint64>(lane + 1) * 2891336453ULL + 277803737ULL);
                        const auto randomBits = ((seed >> ((seed >> 28U) + 4U)) ^ seed) * 277803737U;
                        const float randomValue = static_cast<float>((randomBits >> 8U) & 0x00ffffffU) / 16777215.0f;
                        if (randomValue <= probability)
                            triggerPad(lanePads[lane], getStepVelocity(lane, laneStep));
                    }
                    lastSequencerStep = absoluteStep;
                }
            } else lastSequencerStep = -1;
        }
    }

    for (const auto metadata : midi) {
        const auto msg = metadata.getMessage();
        if (msg.isNoteOn()) {
            const int pad = msg.getNoteNumber() - 36;
            if (pad >= 0 && pad < padCount) triggerPad(pad, msg.getFloatVelocity());
        }
    }

    if (!voiceLock.tryEnter()) return;
    const int outChannels = buffer.getNumChannels();
    const float master = masterLevel.load();
    for (auto& voice : voices) {
        if (!voice.active || voice.data.getNumSamples() == 0) continue;
        const int sourceChannels = voice.data.getNumChannels();
        for (int sample = 0; sample < buffer.getNumSamples(); ++sample) {
            const auto padIndex = static_cast<size_t>(&voice - voices.data());
            const int last = voice.data.getNumSamples() - 1;
            const int start = juce::jlimit(0, last, static_cast<int>(std::round(padSampleStart[padIndex].load() * last)));
            const int end = juce::jlimit(start + 1, last, static_cast<int>(std::round(padSampleEnd[padIndex].load() * last)));
            const int index = static_cast<int>(voice.position);
            const bool reversed = padReverse[padIndex].load();
            if (index < start || index > end) { voice.active = false; break; }
            const int candidateNext = reversed ? index - 1 : index + 1;
            const int nextIndex = candidateNext >= start && candidateNext <= end ? candidateNext : index;
            const float fraction = static_cast<float>(voice.position - index);
            const float rate = modRates[padIndex].load();
            const float depth = modDepths[padIndex].load();
            const int destination = modDestinations[padIndex].load();
            const double phase = voice.lfoPhase / juce::MathConstants<double>::twoPi;
            const int shape = modShapes[padIndex].load();
            float lfo = 0.0f;
            if (shape == 0) lfo = std::sin(static_cast<float>(voice.lfoPhase));
            else if (shape == 1) lfo = static_cast<float>(1.0 - 4.0 * std::abs(phase - 0.5));
            else if (shape == 2) lfo = static_cast<float>(2.0 * phase - 1.0);
            else if (shape == 3) lfo = static_cast<float>(1.0 - 2.0 * phase);
            else if (shape == 4) lfo = phase < 0.5 ? 1.0f : -1.0f;
            else {
                auto hash = static_cast<std::uint32_t>(voice.lfoCycle + static_cast<juce::uint64>(padIndex + 1) * 0x9e3779b9ULL);
                hash ^= hash >> 16U; hash *= 0x7feb352dU; hash ^= hash >> 15U; hash *= 0x846ca68bU; hash ^= hash >> 16U;
                lfo = static_cast<float>(hash & 0x00ffffffU) / 8388607.5f - 1.0f;
            }
            voice.lfoPhase += juce::MathConstants<double>::twoPi * static_cast<double>(rate) / currentSampleRate;
            if (voice.lfoPhase >= juce::MathConstants<double>::twoPi) { voice.lfoPhase -= juce::MathConstants<double>::twoPi; ++voice.lfoCycle; }
            const float mod = lfo * depth;
            float gain = 1.0f;
            double pitchMultiplier = 1.0;
            float pan = 0.0f;
            if (destination == 0) gain = juce::jlimit(0.0f, 1.0f, 1.0f - depth * 0.5f + mod * 0.5f);
            else if (destination == 1) pitchMultiplier = 1.0 + static_cast<double>(mod) * 0.12;
            else pan = mod;
            for (int ch = 0; ch < outChannels; ++ch) {
                const int src = juce::jmin(ch, sourceChannels - 1);
                const float a = voice.data.getSample(src, index);
                const float b = nextIndex >= 0 && nextIndex < voice.data.getNumSamples() ? voice.data.getSample(src, nextIndex) : 0.0f;
                float channelGain = 1.0f;
                if (outChannels > 1) channelGain = ch == 0 ? std::sqrt(0.5f * (1.0f - pan)) : std::sqrt(0.5f * (1.0f + pan));
                buffer.addSample(ch, sample, (a + (b - a) * fraction) * voice.velocity * master * gain * channelGain);
            }
            const double semitoneRatio = std::pow(2.0, static_cast<double>(padPitch[padIndex].load()) / 12.0);
            voice.position += voice.increment * pitchMultiplier * semitoneRatio * (reversed ? -1.0 : 1.0);
        }
    }
    voiceLock.exit();
}

void CoreDrumachineAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = parameters.copyState();
    juce::ValueTree extraSnapshot;
    std::array<juce::String, padCount> sampleNameSnapshot;
    std::array<bool, padCount> sampleLoaded {};
    {
        const juce::ScopedLock lock(voiceLock);
        extraSnapshot = extraState.createCopy();
        for (int i = 0; i < padCount; ++i) {
            const auto index = static_cast<size_t>(i);
            sampleLoaded[index] = voices[index].data.getNumSamples() > 0;
            sampleNameSnapshot[index] = sampleNames[index];
        }
    }
    state.appendChild(extraSnapshot, nullptr);
    for (int i = 0; i < padCount; ++i) {
        const auto index = static_cast<size_t>(i);
        state.setProperty("sample" + juce::String(i),
            sampleLoaded[index] ? sampleNameSnapshot[index] : juce::String(), nullptr);
        state.setProperty("modRate" + juce::String(i), modRates[index].load(), nullptr);
        state.setProperty("modDepth" + juce::String(i), modDepths[index].load(), nullptr);
        state.setProperty("modDestination" + juce::String(i), modDestinations[index].load(), nullptr);
        state.setProperty("modShape" + juce::String(i), modShapes[index].load(), nullptr);
        state.setProperty("padPitch" + juce::String(i), padPitch[index].load(), nullptr);
        state.setProperty("padReverse" + juce::String(i), padReverse[index].load(), nullptr);
        state.setProperty("padSampleStart" + juce::String(i), padSampleStart[index].load(), nullptr);
        state.setProperty("padSampleEnd" + juce::String(i), padSampleEnd[index].load(), nullptr);
    }
    for (int lane = 0; lane < laneCount; ++lane) {
        state.setProperty("laneLength" + juce::String(lane), getLaneLength(lane), nullptr);
        for (int step = 0; step < stepCount; ++step) {
            const auto key = juce::String(lane) + "_" + juce::String(step);
            state.setProperty("stepEnabled" + key, getStep(lane, step), nullptr);
            state.setProperty("stepProbability" + key, getStepProbability(lane, step), nullptr);
            state.setProperty("stepVelocity" + key, getStepVelocity(lane, step), nullptr);
        }
    }
    if (auto xml = state.createXml()) copyXmlToBinary(*xml, destData);
}
void CoreDrumachineAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary(data, sizeInBytes)) {
        auto state = juce::ValueTree::fromXml(*xml);
        if (state.isValid()) {
            parameters.replaceState(state);
            auto extra = state.getChildWithName("CORE_DRUMACHINE_STATE");
            std::array<juce::String, padCount> samplePaths;
            {
                const juce::ScopedLock lock(voiceLock);
                if (extra.isValid()) extraState = extra;
                for (int i = 0; i < padCount; ++i) {
                    const auto index = static_cast<size_t>(i);
                    const auto name = state.getProperty("sample" + juce::String(i)).toString();
                    if (name.isNotEmpty()) sampleNames[index] = name;
                    samplePaths[index] = extraState.getProperty("samplePath" + juce::String(i)).toString();
                }
            }
            for (int lane = 0; lane < laneCount; ++lane) {
                setLaneLength(lane, static_cast<int>(state.getProperty("laneLength" + juce::String(lane), stepCount)));
                for (int step = 0; step < stepCount; ++step) {
                    const auto key = juce::String(lane) + "_" + juce::String(step);
                    setStep(lane, step, static_cast<bool>(state.getProperty("stepEnabled" + key, getStep(lane, step))));
                    setStepProbability(lane, step, static_cast<float>(state.getProperty("stepProbability" + key, 1.0)));
                    setStepVelocity(lane, step, static_cast<float>(state.getProperty("stepVelocity" + key, 1.0)));
                }
            }
            for (int i = 0; i < padCount; ++i) {
                const auto index = static_cast<size_t>(i);
                modRates[index].store(juce::jlimit(0.05f, 20.0f, static_cast<float>(state.getProperty("modRate" + juce::String(i), 2.0))));
                modDepths[index].store(juce::jlimit(0.0f, 1.0f, static_cast<float>(state.getProperty("modDepth" + juce::String(i), 0.0))));
                modDestinations[index].store(juce::jlimit(0, 2, static_cast<int>(state.getProperty("modDestination" + juce::String(i), 0))));
                modShapes[index].store(juce::jlimit(0, 5, static_cast<int>(state.getProperty("modShape" + juce::String(i), 0))));
                padPitch[index].store(juce::jlimit(-24.0f, 24.0f, static_cast<float>(state.getProperty("padPitch" + juce::String(i), 0.0))));
                padReverse[index].store(static_cast<bool>(state.getProperty("padReverse" + juce::String(i), false)));
                padSampleStart[index].store(juce::jlimit(0.0f, 0.99f, static_cast<float>(state.getProperty("padSampleStart" + juce::String(i), 0.0))));
                padSampleEnd[index].store(juce::jlimit(padSampleStart[index].load() + 0.01f, 1.0f, static_cast<float>(state.getProperty("padSampleEnd" + juce::String(i), 1.0))));
                if (samplePaths[index].isNotEmpty()) {
                    const juce::File sampleFile(samplePaths[index]);
                    if (sampleFile.existsAsFile())
                        loadSample(i, sampleFile);
                }
            }
        }
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new CoreDrumachineAudioProcessor();
}
