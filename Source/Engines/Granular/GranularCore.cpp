#include "GranularCore.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace core::granular
{
namespace
{
constexpr double twoPi = 6.283185307179586476925286766559;
}

Player::Player(std::shared_ptr<const core::sample::SampleData> source,
               double requestedOutputRate) noexcept
    : sample(std::move(source))
{
    for (std::size_t i = 0; i < hannWindow.size(); ++i)
    {
        const auto phase = static_cast<double>(i) / static_cast<double>(hannWindow.size() - 1);
        hannWindow[i] = static_cast<float>(0.5 - 0.5 * std::cos(twoPi * phase));
    }

    if (sample == nullptr)
    {
        error = Error::missingSample;
        return;
    }
    if ((sample->numChannels() != 1 && sample->numChannels() != 2)
        || sample->numFrames() == 0
        || !std::isfinite(sample->sampleRate())
        || sample->sampleRate() <= 0.0
        || sample->sampleRate() > 768000.0
        || sample->channelData(0) == nullptr
        || (sample->numChannels() == 2 && sample->channelData(1) == nullptr))
    {
        error = Error::invalidSample;
        return;
    }
    if (!std::isfinite(requestedOutputRate)
        || requestedOutputRate < minOutputSampleRate
        || requestedOutputRate > maxOutputSampleRate)
    {
        error = Error::unsupportedOutputSampleRate;
        return;
    }

    outputRate = requestedOutputRate;
    error = Error::none;
}

bool Player::setParameters(const Parameters& input) noexcept
{
    if (!std::isfinite(input.position)
        || !std::isfinite(input.grainSizeMs)
        || !std::isfinite(input.densityHz)
        || !std::isfinite(input.pitchSemitones)
        || !std::isfinite(input.positionJitter))
    {
        parameterStatus = ParameterStatus::invalidNonFinite;
        return false;
    }

    auto accepted = input;
    const auto outside = accepted.position < 0.0 || accepted.position > 1.0
                      || accepted.grainSizeMs < minGrainSizeMs
                      || accepted.grainSizeMs > maxGrainSizeMs
                      || accepted.densityHz < 0.0 || accepted.densityHz > maxDensityHz
                      || accepted.pitchSemitones < -maxPitchSemitones
                      || accepted.pitchSemitones > maxPitchSemitones
                      || accepted.positionJitter < 0.0 || accepted.positionJitter > 1.0;
    accepted.position = std::clamp(accepted.position, 0.0, 1.0);
    accepted.grainSizeMs = std::clamp(accepted.grainSizeMs, minGrainSizeMs, maxGrainSizeMs);
    accepted.densityHz = std::clamp(accepted.densityHz, 0.0, maxDensityHz);
    accepted.pitchSemitones = std::clamp(accepted.pitchSemitones,
                                         -maxPitchSemitones, maxPitchSemitones);
    accepted.positionJitter = std::clamp(accepted.positionJitter, 0.0, 1.0);
    currentParameters = accepted;
    parameterStatus = outside ? ParameterStatus::clamped : ParameterStatus::valid;
    return true;
}

std::uint32_t Player::nextRandom(std::uint32_t& state) noexcept
{
    // xorshift32; a fixed per-Player state keeps renders reproducible.
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
}

double Player::wrapPosition(double position, double length) noexcept
{
    auto wrapped = std::fmod(position, length);
    if (wrapped < 0.0)
        wrapped += length;
    return wrapped >= length ? 0.0 : wrapped;
}

void Player::reset(std::uint32_t seed) noexcept
{
    for (auto& grain : grains)
        grain = {};
    activeGrainCount = 0;
    droppedLaunches = 0;
    randomState = seed == 0 ? 0x6D2B79F5u : seed;
    densityPhase = 0.0;
    noteIsActive = false;
}

bool Player::noteOn(const Parameters& input, std::uint32_t seed) noexcept
{
    if (!isReady())
        return false;
    if (!setParameters(input))
        return false;

    reset(seed);
    noteIsActive = true;
    return launchGrain(currentParameters);
}

bool Player::launchGrain(const Parameters& parameters) noexcept
{
    if (activeGrainCount >= maxGrains)
    {
        if (droppedLaunches != std::numeric_limits<std::uint64_t>::max())
            ++droppedLaunches;
        return false;
    }

    auto found = grains.end();
    for (auto it = grains.begin(); it != grains.end(); ++it)
        if (!it->active)
        {
            found = it;
            break;
        }
    if (found == grains.end())
        return false;

    const auto sampleFrames = sample->numFrames();
    const auto lastFrame = static_cast<double>(sampleFrames - 1);
    const auto jitter = static_cast<double>(nextRandom(randomState))
                      / static_cast<double>(std::numeric_limits<std::uint32_t>::max()) * 2.0 - 1.0;
    auto position = parameters.position * lastFrame
                  + jitter * parameters.positionJitter * static_cast<double>(sampleFrames);
    if (parameters.loop)
        position = wrapPosition(position, static_cast<double>(sampleFrames));
    else
        position = std::clamp(position, 0.0, lastFrame);

    const auto frames = std::clamp(
        static_cast<std::uint64_t>(std::llround(parameters.grainSizeMs * 0.001 * outputRate)),
        std::uint64_t{ 2 }, static_cast<std::uint64_t>(maxGrainSizeMs * 0.001 * outputRate));
    *found = { position, 0, static_cast<std::uint32_t>(frames),
               parameters.loop, parameters.reverse, true };
    ++activeGrainCount;
    return true;
}

float Player::readSample(int channel, double position, bool loop) const noexcept
{
    const auto frameCount = sample->numFrames();
    const auto length = static_cast<double>(frameCount);
    if (loop)
        position = wrapPosition(position, length);
    else
        position = std::clamp(position, 0.0, length - 1.0);

    const auto base = static_cast<std::int64_t>(std::floor(position));
    const auto fraction = position - static_cast<double>(base);
    const auto* data = sample->channelData(channel);
    const auto frameAt = [frameCount, loop, data](std::int64_t index) noexcept
    {
        if (loop)
        {
            const auto signedLength = static_cast<std::int64_t>(frameCount);
            index %= signedLength;
            if (index < 0)
                index += signedLength;
        }
        else
            index = std::clamp(index, std::int64_t{ 0 },
                               static_cast<std::int64_t>(frameCount - 1));
        return data[static_cast<std::size_t>(index)];
    };

    // Cubic Hermite interpolation with sample-rate/pitch-adjusted read steps.
    // This is smoother than linear interpolation but is not a band-limited
    // resampler; extreme upward transposition can still alias.
    const auto y0 = static_cast<double>(frameAt(base - 1));
    const auto y1 = static_cast<double>(frameAt(base));
    const auto y2 = static_cast<double>(frameAt(base + 1));
    const auto y3 = static_cast<double>(frameAt(base + 2));
    const auto t = fraction;
    const auto t2 = t * t;
    const auto t3 = t2 * t;
    const auto interpolated = 0.5 * ((2.0 * y1)
                                     + (-y0 + y2) * t
                                     + (2.0 * y0 - 5.0 * y1 + 4.0 * y2 - y3) * t2
                                     + (-y0 + 3.0 * y1 - 3.0 * y2 + y3) * t3);
    const auto maximum = static_cast<double>(std::numeric_limits<float>::max());
    if (!std::isfinite(interpolated))
        return 0.0f;
    return static_cast<float>(std::clamp(interpolated, -maximum, maximum));
}

float Player::readWindow(std::uint32_t age, std::uint32_t length) const noexcept
{
    if (length <= 1)
        return 0.0f;
    const auto tablePosition = static_cast<double>(age)
                             * static_cast<double>(windowTableSize - 1)
                             / static_cast<double>(length - 1);
    const auto first = std::min(static_cast<std::size_t>(tablePosition), windowTableSize - 1);
    const auto second = std::min(first + 1, windowTableSize - 1);
    const auto fraction = static_cast<float>(tablePosition - static_cast<double>(first));
    return hannWindow[first] + fraction * (hannWindow[second] - hannWindow[first]);
}

core::sample::StereoSample Player::process(const Parameters& input) noexcept
{
    if (!isReady())
        return {};

    setParameters(input);
    const auto& parameters = currentParameters;
    const auto pitchRatio = std::pow(2.0, parameters.pitchSemitones / 12.0);
    const auto sourceStep = sample->sampleRate() / outputRate * pitchRatio;

    double left = 0.0;
    double right = 0.0;
    double windowSum = 0.0;
    double largestWindow = 0.0;
    for (auto& grain : grains)
    {
        if (!grain.active)
            continue;
        if (grain.age >= grain.length)
        {
            grain.active = false;
            --activeGrainCount;
            continue;
        }

        const auto window = static_cast<double>(readWindow(grain.age, grain.length));
        const auto leftValue = static_cast<double>(readSample(0, grain.sourcePosition, grain.loop));
        const auto rightValue = sample->numChannels() == 1
            ? leftValue
            : static_cast<double>(readSample(1, grain.sourcePosition, grain.loop));
        left += leftValue * window;
        right += rightValue * window;
        windowSum += window;
        largestWindow = std::max(largestWindow, window);

        grain.sourcePosition += grain.reverse ? -sourceStep : sourceStep;
        ++grain.age;
        if (grain.age >= grain.length)
        {
            grain.active = false;
            --activeGrainCount;
        }
    }

    if (noteIsActive)
    {
        densityPhase += parameters.densityHz / outputRate;
        if (densityPhase >= 1.0)
        {
            densityPhase -= 1.0;
            launchGrain(parameters);
        }
    }

    if (windowSum <= 1.0e-12)
        return {};

    // Normalize overlapping windows to their largest individual window. This
    // avoids a linear gain increase with density while preserving a lone
    // grain's Hann attack/release.
    const auto gain = largestWindow / windowSum;
    const auto boundedOutput = [gain](double value) noexcept
    {
        const auto output = value * gain;
        if (!std::isfinite(output))
            return 0.0f;
        const auto maximum = static_cast<double>(std::numeric_limits<float>::max());
        return static_cast<float>(std::clamp(output, -maximum, maximum));
    };
    return { boundedOutput(left), boundedOutput(right) };
}
}
