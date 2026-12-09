#include "../Source/Engines/Granular/GranularCore.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <iostream>
#include <limits>
#include <memory>
#include <new>
#include <stdexcept>
#include <utility>
#include <vector>

namespace
{
std::atomic<bool> countAllocations { false };
std::atomic<std::uint64_t> allocationCount { 0 };

void require(bool condition, const char* message)
{
    if (!condition)
        throw std::runtime_error(message);
}

using Bytes = std::vector<unsigned char>;
using Sample = core::sample::SampleData;
using CorePlayer = core::granular::Player;

class Player final
{
public:
    using Parameters = CorePlayer::Parameters;
    using Stats = CorePlayer::Stats;
    using Error = CorePlayer::Error;
    using ParameterStatus = CorePlayer::ParameterStatus;
    static constexpr auto maxGrains = CorePlayer::maxGrains;
    static constexpr auto minGrainSizeMs = CorePlayer::minGrainSizeMs;
    static constexpr auto maxGrainSizeMs = CorePlayer::maxGrainSizeMs;
    static constexpr auto maxDensityHz = CorePlayer::maxDensityHz;
    static constexpr auto maxPitchSemitones = CorePlayer::maxPitchSemitones;

    Player(std::shared_ptr<const Sample> source, double rate)
        : sample(std::move(source))
    {
        core.prepare(rate);
    }

    bool isReady() const noexcept { return sample != nullptr && core.isReady(); }
    Error getError() const noexcept { return core.getError(); }
    ParameterStatus getParameterStatus() const noexcept { return core.getParameterStatus(); }
    Parameters getParameters() const noexcept { return core.getParameters(); }
    bool setParameters(const Parameters& parameters) noexcept { return core.setParameters(parameters); }
    bool noteOn(const Parameters& parameters, std::uint32_t seed = 0x6D2B79F5u) noexcept
    {
        return isReady() && core.noteOn(parameters, seed);
    }
    void noteOff() noexcept { core.noteOff(); }
    void reset(std::uint32_t seed = 0x6D2B79F5u) noexcept { core.reset(seed); }
    Stats getStats() const noexcept { return core.getStats(); }
    core::sample::StereoSample process(const Parameters& parameters) noexcept
    {
        return isReady() ? core.process(*sample, parameters) : core::sample::StereoSample {};
    }

private:
    std::shared_ptr<const Sample> sample;
    CorePlayer core;
};

void put16(Bytes& bytes, std::uint16_t value)
{
    bytes.push_back(static_cast<unsigned char>(value));
    bytes.push_back(static_cast<unsigned char>(value >> 8));
}

void put32(Bytes& bytes, std::uint32_t value)
{
    put16(bytes, static_cast<std::uint16_t>(value));
    put16(bytes, static_cast<std::uint16_t>(value >> 16));
}

void putTag(Bytes& bytes, const char* tag)
{
    bytes.insert(bytes.end(), tag, tag + 4);
}

std::shared_ptr<const Sample> makeFloatWav(
    int channels, std::uint32_t sampleRate, std::size_t frames,
    const std::function<float(int, std::size_t)>& source)
{
    Bytes audio;
    audio.reserve(frames * static_cast<std::size_t>(channels) * sizeof(float));
    for (std::size_t frame = 0; frame < frames; ++frame)
        for (int channel = 0; channel < channels; ++channel)
        {
            const auto value = source(channel, frame);
            std::uint32_t bits = 0;
            std::memcpy(&bits, &value, sizeof(value));
            put32(audio, bits);
        }

    Bytes wav;
    putTag(wav, "RIFF");
    put32(wav, static_cast<std::uint32_t>(36 + audio.size()));
    putTag(wav, "WAVE");
    putTag(wav, "fmt ");
    put32(wav, 16);
    put16(wav, 3);
    put16(wav, static_cast<std::uint16_t>(channels));
    put32(wav, sampleRate);
    put32(wav, sampleRate * static_cast<std::uint32_t>(channels * sizeof(float)));
    put16(wav, static_cast<std::uint16_t>(channels * sizeof(float)));
    put16(wav, 32);
    putTag(wav, "data");
    put32(wav, static_cast<std::uint32_t>(audio.size()));
    wav.insert(wav.end(), audio.begin(), audio.end());

    const auto decoded = core::sample::decodeWav(wav.data(), wav.size());
    require(decoded.sample != nullptr, "Could not decode synthetic WAV");
    return decoded.sample;
}

Player::Parameters baseParameters()
{
    Player::Parameters parameters;
    parameters.position = 0.0;
    parameters.grainSizeMs = 100.0;
    parameters.densityHz = 0.0;
    parameters.pitchSemitones = 0.0;
    parameters.positionJitter = 0.0;
    parameters.loop = true;
    return parameters;
}

std::uint64_t countZeroCrossings(const std::vector<float>& audio,
                                 std::size_t start, std::size_t end)
{
    std::uint64_t crossings = 0;
    for (std::size_t i = start + 1; i < end; ++i)
        if ((audio[i - 1] < 0.0f && audio[i] >= 0.0f)
            || (audio[i - 1] >= 0.0f && audio[i] < 0.0f))
            ++crossings;
    return crossings;
}

void testInitializationAndLimits()
{
    Player missing({}, 48000.0);
    require(!missing.isReady(), "Missing sample must prevent rendering");
    require(!missing.noteOn(baseParameters()), "Cannot start a note without a sample");
    require(missing.process(baseParameters()).left == 0.0f,
            "Failed player must produce silence");

    const auto source = makeFloatWav(1, 48000, 1024,
        [](int, std::size_t) { return 0.25f; });
    Player badLowRate(source, 100.0);
    Player badNanRate(source, std::numeric_limits<double>::quiet_NaN());
    Player badHighRate(source, 768000.0);
    require(badLowRate.getError() == Player::Error::unsupportedOutputSampleRate
            && badNanRate.getError() == Player::Error::unsupportedOutputSampleRate
            && badHighRate.getError() == Player::Error::unsupportedOutputSampleRate,
            "Unsupported output rates must fail explicitly");

    Player valid(source, 48000.0);
    auto parameters = baseParameters();
    parameters.position = 4.0;
    parameters.grainSizeMs = 0.0;
    parameters.densityHz = 1.0e9;
    parameters.pitchSemitones = 1000.0;
    parameters.positionJitter = 2.0;
    require(valid.noteOn(parameters), "Valid sample/output rate should start");
    require(valid.getParameterStatus() == Player::ParameterStatus::clamped,
            "Finite out-of-range controls must report clamping");
    const auto accepted = valid.getParameters();
    require(accepted.position == 1.0 && accepted.grainSizeMs == Player::minGrainSizeMs
            && accepted.densityHz == Player::maxDensityHz
            && accepted.pitchSemitones == Player::maxPitchSemitones
            && accepted.positionJitter == 1.0,
            "Finite controls must clamp to the documented limits");
    for (int i = 0; i < 128; ++i)
    {
        const auto rendered = valid.process(parameters);
        require(std::isfinite(rendered.left) && std::isfinite(rendered.right),
                "Out-of-range controls must be clamped to finite output");
    }
    require(valid.getStats().activeGrains <= Player::maxGrains,
            "Clamped controls must not exceed the fixed grain pool");

    auto invalid = parameters;
    invalid.position = 0.25;
    invalid.pitchSemitones = std::numeric_limits<double>::quiet_NaN();
    const auto previous = valid.getParameters();
    require(!valid.setParameters(invalid)
            && valid.getParameterStatus() == Player::ParameterStatus::invalidNonFinite,
            "Non-finite controls must be rejected and reported");
    require(valid.getParameters().position == previous.position
            && valid.getParameters().pitchSemitones == previous.pitchSemitones,
            "Rejected controls must preserve the previous accepted values");
}

void testHannWindowAndOneShotTail()
{
    const auto source = makeFloatWav(1, 48000, 48000,
        [](int, std::size_t) { return 0.5f; });
    Player player(source, 48000.0);
    auto parameters = baseParameters();
    parameters.grainSizeMs = 20.0;
    parameters.loop = false;
    require(player.noteOn(parameters, 123), "Note-on failed");

    const auto first = player.process(parameters);
    require(std::abs(first.left) < 1.0e-6f && std::abs(first.right) < 1.0e-6f,
            "Hann window must begin at zero");
    float middle = 0.0f;
    for (int i = 1; i < 480; ++i)
        middle = player.process(parameters).left;
    require(middle > 0.45f, "Hann window must rise audibly through the grain");
    for (int i = 480; i < 960; ++i)
        player.process(parameters);
    require(player.getStats().activeGrains == 0,
            "A zero-density one-shot grain must finish at its configured duration");
    require(player.process(parameters).left == 0.0f,
            "Completed one-shot must not continue sounding");
}

void testIndependentPositionAndStereo()
{
    const auto source = makeFloatWav(2, 48000, 48000,
        [](int channel, std::size_t frame)
        {
            const auto value = static_cast<float>(frame) / 48000.0f;
            return channel == 0 ? value : -value;
        });
    auto parameters = baseParameters();
    parameters.grainSizeMs = 50.0;
    Player atStart(source, 48000.0);
    Player atMiddle(source, 48000.0);
    parameters.position = 0.0;
    require(atStart.noteOn(parameters, 8), "Start-position note-on failed");
    parameters.position = 0.5;
    require(atMiddle.noteOn(parameters, 8), "Middle-position note-on failed");

    core::sample::StereoSample startSample, middleSample;
    for (int i = 0; i < 1000; ++i)
    {
        startSample = atStart.process(parameters);
        middleSample = atMiddle.process(parameters);
    }
    require(middleSample.left > startSample.left + 0.2f,
            "Changing source position must move the grain read head");
    require(std::abs(middleSample.left + middleSample.right) < 1.0e-5f,
            "Stereo sample channels must remain distinct and in phase");
}

void testDualMonoAndAssetSwap()
{
    const auto waveform = [](std::size_t frame)
    {
        return static_cast<float>(std::sin(static_cast<double>(frame) * 0.13) * 0.8);
    };
    const auto mono = makeFloatWav(1, 44100, 127,
        [&](int, std::size_t frame) { return waveform(frame); });
    const auto dual = makeFloatWav(2, 44100, 127,
        [&](int, std::size_t frame) { return waveform(frame); });
    const auto stereo = makeFloatWav(2, 44100, 127,
        [&](int channel, std::size_t frame)
        {
            return channel == 1 && frame == 126 ? -0.75f : waveform(frame);
        });
    const auto signedZero = makeFloatWav(2, 44100, 2,
        [](int channel, std::size_t) { return channel == 0 ? 0.0f : -0.0f; });
    require(dual->hasIdenticalChannels() && !stereo->hasIdenticalChannels()
            && !mono->hasIdenticalChannels() && !signedZero->hasIdenticalChannels(),
            "Dual-mono detection must compare every decoded float bitwise");

    CorePlayer optimized, reference;
    require(optimized.prepare(48000.0) && reference.prepare(48000.0), "Prepare dual-mono test");
    auto parameters = baseParameters();
    parameters.position = 0.99;
    parameters.densityHz = 200.0;
    parameters.grainSizeMs = 50.0;
    parameters.pitchSemitones = 7.0;
    require(optimized.noteOn(parameters) && reference.noteOn(parameters), "Start dual-mono test");
    bool heardStereoDifference = false;
    for (int i = 0; i < 5000; ++i)
    {
        const auto swapped = i >= 2500;
        const auto actual = optimized.process(swapped ? *stereo : *dual, parameters);
        const auto expected = reference.process(swapped ? *stereo : *mono, parameters);
        require(actual.left == expected.left && actual.right == expected.right,
                "Dual-mono optimization or live asset swap changed the render");
        heardStereoDifference |= swapped && actual.left != actual.right;
    }
    require(heardStereoDifference, "Asset swap must restore independent stereo interpolation");
}

void testPitchAndSampleRateAwareInterpolation()
{
    constexpr std::uint32_t sourceRate = 48000;
    constexpr std::size_t sourceFrames = sourceRate;
    constexpr double sourceFrequency = 1000.0;
    const auto source = makeFloatWav(1, sourceRate, sourceFrames,
        [=](int, std::size_t frame)
        {
            return static_cast<float>(std::sin(2.0 * 3.14159265358979323846
                                               * sourceFrequency * frame / sourceRate));
        });

    auto unityParameters = baseParameters();
    unityParameters.grainSizeMs = 80.0;
    auto octaveParameters = unityParameters;
    octaveParameters.pitchSemitones = 12.0;
    Player unity(source, 48000.0);
    Player octaveUp(source, 48000.0);
    require(unity.noteOn(unityParameters, 44), "Unity-pitch note-on failed");
    require(octaveUp.noteOn(octaveParameters, 44), "Transposed note-on failed");

    std::vector<float> unityAudio(4800), octaveAudio(4800);
    for (std::size_t i = 0; i < unityAudio.size(); ++i)
    {
        unityAudio[i] = unity.process(unityParameters).left;
        octaveAudio[i] = octaveUp.process(octaveParameters).left;
    }
    const auto unityCrossings = countZeroCrossings(unityAudio, 480, 4320);
    const auto octaveCrossings = countZeroCrossings(octaveAudio, 480, 4320);
    require(unityCrossings > 60 && octaveCrossings > unityCrossings * 1.8,
            "Pitch ratio must change sample read speed by the requested octave");

    Player halfRate(source, 24000.0);
    require(halfRate.noteOn(unityParameters, 44), "Different-output-rate note-on failed");
    std::vector<float> halfRateAudio(1920);
    for (auto& value : halfRateAudio)
        value = halfRate.process(unityParameters).left;
    const auto halfRateCrossings = countZeroCrossings(halfRateAudio, 240, 1680);
    require(halfRateCrossings > 20 && halfRateCrossings < unityCrossings,
            "Source/output sample-rate ratio must be reflected in interpolation steps");
}

void testInterpolationBoundariesAndPitchAutomation()
{
    const auto makeSource = [](std::size_t frames)
    {
        return makeFloatWav(2, 44100, frames, [](int channel, std::size_t frame)
        {
            return static_cast<float>(std::sin(static_cast<double>(frame) * 0.73
                                               + channel * 1.17) * 0.8);
        });
    };
    const auto shortSource = makeSource(2);
    for (const auto frames : { std::size_t{1}, std::size_t{2}, std::size_t{7}, std::size_t{31} })
    {
        const auto source = makeSource(frames);
        for (const bool loop : { false, true })
            for (const bool reverse : { false, true })
            {
                CorePlayer player;
                require(player.prepare(48000.0), "Boundary test prepare failed");
                auto parameters = baseParameters();
                parameters.position = 0.63;
                parameters.grainSizeMs = 20.0;
                parameters.loop = loop;
                parameters.reverse = reverse;
                require(player.noteOn(parameters), "Boundary test note-on failed");
                auto position = parameters.position * static_cast<double>(frames - 1);
                for (int age = 0; age < 900; ++age)
                {
                    // Also change file length while a grain is running; the core
                    // contract permits a different caller-pinned asset per call.
                    const auto& active = age < 450 ? *source : *shortSource;
                    const auto count = static_cast<std::int64_t>(active.numFrames());
                    parameters.pitchSemitones = -8.0 + 16.0 * age / 899.0;
                    const auto output = player.process(active, parameters);
                    auto readPosition = position;
                    if (loop)
                    {
                        readPosition = std::fmod(readPosition, static_cast<double>(count));
                        if (readPosition < 0.0)
                            readPosition += static_cast<double>(count);
                        if (readPosition >= static_cast<double>(count))
                            readPosition = 0.0;
                    }
                    else
                        readPosition = std::clamp(readPosition, 0.0, static_cast<double>(count - 1));
                    const auto base = static_cast<std::int64_t>(std::floor(readPosition));
                    const auto t = readPosition - static_cast<double>(base);
                    const auto tablePosition = static_cast<double>(age)
                                             * (CorePlayer::windowTableSize - 1) / 959.0;
                    const auto first = static_cast<std::size_t>(tablePosition);
                    const auto fraction = static_cast<float>(tablePosition - first);
                    const auto hann = [](std::size_t i)
                    {
                        return static_cast<float>(0.5 - 0.5 * std::cos(
                            6.2831853071795864769 * i / (CorePlayer::windowTableSize - 1)));
                    };
                    const auto window = hann(first) + fraction * (hann(first + 1) - hann(first));
                    for (int channel = 0; channel < 2; ++channel)
                    {
                        const auto tap = [&](std::int64_t index)
                        {
                            if (loop)
                            {
                                index %= count;
                                if (index < 0) index += count;
                            }
                            else
                                index = std::clamp(index, std::int64_t{0}, count - 1);
                            return static_cast<double>(active.channelData(channel)[index]);
                        };
                        const auto y0 = tap(base - 1), y1 = tap(base);
                        const auto y2 = tap(base + 1), y3 = tap(base + 2);
                        const auto t2 = t * t, t3 = t2 * t;
                        const auto reference = static_cast<float>(0.5 * (2 * y1 + (-y0 + y2) * t
                            + (2 * y0 - 5 * y1 + 4 * y2 - y3) * t2
                            + (-y0 + 3 * y1 - 3 * y2 + y3) * t3)) * window;
                        const auto actual = channel == 0 ? output.left : output.right;
                        require(std::abs(actual - reference) < 2.0e-5f,
                                "Cubic boundary, stereo, asset swap or pitch automation regression");
                    }
                    const auto step = 44100.0 / 48000.0 * std::pow(2.0, parameters.pitchSemitones / 12.0);
                    position += reverse ? -step : step;
                }
            }
    }
}

void testDeterministicJitterAndReset()
{
    const auto source = makeFloatWav(1, 48000, 48000,
        [](int, std::size_t frame) { return static_cast<float>(frame) / 48000.0f; });
    Player first(source, 48000.0);
    Player second(source, 48000.0);
    auto parameters = baseParameters();
    parameters.position = 0.5;
    parameters.positionJitter = 0.4;
    parameters.grainSizeMs = 25.0;
    parameters.densityHz = 40.0;
    require(first.noteOn(parameters, 987654), "First deterministic note-on failed");
    require(second.noteOn(parameters, 987654), "Second deterministic note-on failed");
    for (int i = 0; i < 20000; ++i)
    {
        const auto a = first.process(parameters);
        const auto b = second.process(parameters);
        require(a.left == b.left && a.right == b.right,
                "Same seed and controls must render bit-identical output");
    }

    first.reset(987654);
    second.reset(987654);
    require(first.noteOn(parameters, 987654) && second.noteOn(parameters, 987654),
            "Reset/retrigger failed");
    const auto a = first.process(parameters);
    const auto b = second.process(parameters);
    require(a.left == b.left && a.right == b.right,
            "Reset must restore deterministic scheduler and random state");
}

void testInvalidParameterUpdatePreservesActiveRender()
{
    const auto source = makeFloatWav(1, 48000, 48000,
        [](int, std::size_t frame) { return static_cast<float>(frame) / 48000.0f; });
    Player rejected(source, 48000.0);
    Player reference(source, 48000.0);
    auto parameters = baseParameters();
    parameters.position = 0.1;
    parameters.grainSizeMs = 40.0;
    parameters.densityHz = 25.0;
    parameters.positionJitter = 0.1;
    require(rejected.noteOn(parameters, 1234) && reference.noteOn(parameters, 1234),
            "Parameter-rejection note-on failed");

    for (int i = 0; i < 1200; ++i)
    {
        const auto a = rejected.process(parameters);
        const auto b = reference.process(parameters);
        require(a.left == b.left && a.right == b.right,
                "Reference setup diverged before invalid update");
    }

    auto invalid = parameters;
    invalid.position = 0.9;
    invalid.densityHz = std::numeric_limits<double>::infinity();
    const auto old = rejected.getParameters();
    const auto afterInvalid = rejected.process(invalid);
    const auto referenceFrame = reference.process(parameters);
    require(afterInvalid.left == referenceFrame.left && afterInvalid.right == referenceFrame.right,
            "Invalid process controls must render using the previous valid set");
    require(rejected.getParameterStatus() == Player::ParameterStatus::invalidNonFinite
            && rejected.getParameters().position == old.position
            && rejected.getParameters().densityHz == old.densityHz,
            "Invalid process controls must preserve and report the last accepted set");

    const auto statsBeforeRejectedNote = rejected.getStats();
    require(!rejected.noteOn(invalid, 987)
            && rejected.getStats().activeGrains == statsBeforeRejectedNote.activeGrains
            && rejected.getParameters().position == old.position,
            "Rejected note-on must not reset grains or replace accepted parameters");
    const auto next = rejected.process(parameters);
    const auto expected = reference.process(parameters);
    require(next.left == expected.left && next.right == expected.right,
            "Rejected note-on must leave the active render state unchanged");
    require(rejected.getParameterStatus() == Player::ParameterStatus::valid,
            "A later valid update must clear the invalid-parameter status");
}

void testExtremeFiniteSamplesWithOverlappingGrains()
{
    const auto maximum = std::numeric_limits<float>::max();
    const auto source = makeFloatWav(2, 48000, 48000,
        [maximum](int channel, std::size_t frame)
        {
            const auto left = (frame & 1u) == 0 ? maximum : -maximum;
            return channel == 0 ? left : -left;
        });
    Player player(source, 48000.0);
    auto parameters = baseParameters();
    parameters.position = 0.25;
    parameters.grainSizeMs = 120.0;
    parameters.densityHz = 200.0;
    parameters.pitchSemitones = 12.0;
    require(player.noteOn(parameters, 0x12345678u),
            "Extreme finite WAV must decode and start");

    float largestMagnitude = 0.0f;
    for (int i = 0; i < 12000; ++i)
    {
        const auto output = player.process(parameters);
        require(std::isfinite(output.left) && std::isfinite(output.right)
                && std::abs(output.left) <= maximum
                && std::abs(output.right) <= maximum,
                "Extreme finite interpolation or overlap produced an unbounded output");
        largestMagnitude = std::max(largestMagnitude,
                                    std::max(std::abs(output.left), std::abs(output.right)));
    }
    require(player.getStats().activeGrains > 1,
            "Regression must exercise multiple simultaneous grains");
    require(largestMagnitude > maximum * 0.05f,
            "Extreme finite source must remain audible instead of being silenced by overflow");
}

void testDensitySizeAndNoteOff()
{
    const auto source = makeFloatWav(1, 48000, 48000,
        [](int, std::size_t) { return 0.2f; });
    auto parameters = baseParameters();
    parameters.grainSizeMs = 100.0;
    parameters.densityHz = 0.0;
    Player player(source, 48000.0);
    require(player.noteOn(parameters), "Note-on failed");
    player.noteOff();
    for (int i = 0; i < 100; ++i)
        player.process(parameters);
    require(player.getStats().activeGrains == 0,
            "Note-off before rendering must cancel the pending initial grain");
    require(player.noteOn(parameters), "Second note-on failed");
    for (int i = 0; i < 2400; ++i)
        player.process(parameters);
    require(player.getStats().activeGrains == 1,
            "Zero density must leave only the initial grain active");

    parameters.densityHz = 40.0;
    for (int i = 0; i < 2400; ++i)
        player.process(parameters);
    require(player.getStats().activeGrains >= 2,
            "Density must schedule independent overlapping grains");

    player.noteOff();
    const auto activeAtRelease = player.getStats().activeGrains;
    for (int i = 0; i < 6000; ++i)
        player.process(parameters);
    require(player.getStats().activeGrains == 0
            && player.getStats().activeGrains <= activeAtRelease,
            "Note-off must stop launches and let active grains finish");
}

void testPoolBoundAndDroppedLaunchPolicy()
{
    const auto source = makeFloatWav(1, 48000, 48000,
        [](int, std::size_t) { return 0.1f; });
    Player player(source, 48000.0);
    auto parameters = baseParameters();
    parameters.grainSizeMs = Player::maxGrainSizeMs;
    parameters.densityHz = Player::maxDensityHz;
    require(player.noteOn(parameters, 72), "Saturated note-on failed");
    for (int i = 0; i < 24000; ++i)
    {
        player.process(parameters);
        require(player.getStats().activeGrains <= Player::maxGrains,
                "Active grains exceeded the fixed pool");
    }
    const auto stats = player.getStats();
    require(stats.activeGrains >= Player::maxGrains - 1
            && stats.activeGrains <= Player::maxGrains
            && stats.droppedGrainLaunches > 0,
            "A full pool must deterministically drop new launches and report them");

    player.noteOff();
    for (int i = 0; i < 24000; ++i)
        player.process(parameters);
    require(player.getStats().activeGrains == 0,
            "Saturated pool must still release all grains after note-off");
}

void testRenderDoesNotAllocate()
{
    const auto source = makeFloatWav(2, 44100, 44100,
        [](int channel, std::size_t frame)
        {
            const auto value = static_cast<float>(std::sin(frame * 0.01));
            return channel == 0 ? value : -value;
        });
    Player player(source, 48000.0);
    auto parameters = baseParameters();
    parameters.positionJitter = 0.75;
    parameters.grainSizeMs = 250.0;
    parameters.densityHz = 120.0;
    require(player.noteOn(parameters, 1), "Allocation-test note-on failed");

    allocationCount.store(0);
    countAllocations.store(true);
    bool finiteOutput = true;
    for (int i = 0; i < 100000; ++i)
    {
        const auto output = player.process(parameters);
        if (!std::isfinite(output.left) || !std::isfinite(output.right))
            finiteOutput = false;
    }
    countAllocations.store(false);
    require(finiteOutput && allocationCount.load() == 0,
            "Audio-frame processing must not allocate");
}
}

void* operator new(std::size_t size)
{
    if (countAllocations.load(std::memory_order_relaxed))
        allocationCount.fetch_add(1, std::memory_order_relaxed);
    if (auto* memory = std::malloc(size == 0 ? 1 : size))
        return memory;
    throw std::bad_alloc();
}

void* operator new[](std::size_t size)
{
    if (countAllocations.load(std::memory_order_relaxed))
        allocationCount.fetch_add(1, std::memory_order_relaxed);
    if (auto* memory = std::malloc(size == 0 ? 1 : size))
        return memory;
    throw std::bad_alloc();
}

void operator delete(void* memory) noexcept { std::free(memory); }
void operator delete[](void* memory) noexcept { std::free(memory); }
void operator delete(void* memory, std::size_t) noexcept { std::free(memory); }
void operator delete[](void* memory, std::size_t) noexcept { std::free(memory); }

int main()
{
    try
    {
        testInitializationAndLimits();
        testHannWindowAndOneShotTail();
        testIndependentPositionAndStereo();
        testDualMonoAndAssetSwap();
        testPitchAndSampleRateAwareInterpolation();
        testInterpolationBoundariesAndPitchAutomation();
        testDeterministicJitterAndReset();
        testInvalidParameterUpdatePreservesActiveRender();
        testExtremeFiniteSamplesWithOverlappingGrains();
        testDensitySizeAndNoteOff();
        testPoolBoundAndDroppedLaunchPolicy();
        testRenderDoesNotAllocate();
        std::cout << "Granular core tests passed\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        countAllocations.store(false);
        std::cerr << "Granular core test failed: " << error.what() << '\n';
        return 1;
    }
}
