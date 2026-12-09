#include "GranularCore.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace core::granular
{
namespace
{
constexpr double twoPi = 6.283185307179586476925286766559;
}

Player::Player() noexcept
{
    for (std::size_t i = 0; i < hannWindow.size(); ++i)
    {
        const auto phase = static_cast<double>(i) / static_cast<double>(hannWindow.size() - 1);
        hannWindow[i] = static_cast<float>(0.5 - 0.5 * std::cos(twoPi * phase));
    }
}

bool Player::prepare(double requestedOutputRate) noexcept
{
    if (!std::isfinite(requestedOutputRate)
        || requestedOutputRate < minOutputSampleRate
        || requestedOutputRate > maxOutputSampleRate)
    {
        outputRate = 0.0;
        error = Error::unsupportedOutputSampleRate;
        reset();
        return false;
    }

    outputRate = requestedOutputRate;
    error = Error::none;
    reset();
    return true;
}

bool Player::setParameters(const Parameters& input) noexcept
{
    // Unchanged finite values can bypass validation without quantizing
    // per-sample automation or changing rejection/clamping semantics.
    if (input.position == currentParameters.position
        && input.grainSizeMs == currentParameters.grainSizeMs
        && input.densityHz == currentParameters.densityHz
        && input.pitchSemitones == currentParameters.pitchSemitones
        && input.positionJitter == currentParameters.positionJitter
        && input.loop == currentParameters.loop
        && input.reverse == currentParameters.reverse)
    {
        parameterStatus = ParameterStatus::valid;
        return true;
    }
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
    if (accepted.pitchSemitones != currentParameters.pitchSemitones)
        pitchRatio = std::pow(2.0, accepted.pitchSemitones / 12.0);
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
    initialLaunchPending = false;
}

bool Player::noteOn(const Parameters& input, std::uint32_t seed) noexcept
{
    if (!isReady())
        return false;
    if (!setParameters(input))
        return false;

    reset(seed);
    noteIsActive = true;
    initialLaunchParameters = currentParameters;
    initialLaunchPending = true;
    return true;
}

bool Player::launchGrain(const core::sample::SampleData& sample,
                         const Parameters& parameters) noexcept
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

    const auto sampleFrames = sample.numFrames();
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
    *found = {};
    found->sourcePosition = position;
    found->windowScale = static_cast<double>(windowTableSize - 1)
                       / static_cast<double>(frames - 1);
    found->length = static_cast<std::uint32_t>(frames);
    found->loop = parameters.loop;
    found->reverse = parameters.reverse;
    found->active = true;
    ++activeGrainCount;
    return true;
}

core::sample::StereoSample Player::readSample(const float* left, const float* right,
                                               std::size_t frameCount, Grain& grain) const noexcept
{
    const auto length = static_cast<double>(frameCount);
    double position;
    if (grain.loop)
    {
        // Keep the unwrapped position for asset changes; reuse its wrap offset
        // until it crosses a boundary or the caller supplies a new length.
        if (grain.wrapLength != frameCount)
        {
            grain.wrapLength = frameCount;
            grain.wrapOffset = 0.0;
        }
        position = grain.sourcePosition - grain.wrapOffset;
        if (position < 0.0 || position >= length)
        {
            position = wrapPosition(grain.sourcePosition, length);
            grain.wrapOffset = grain.sourcePosition - position;
        }
    }
    else
        position = std::clamp(grain.sourcePosition, 0.0, length - 1.0);

    const auto base = static_cast<std::size_t>(position);
    const auto fraction = position - static_cast<double>(base);
    const auto before = base > 0 ? base - 1 : (grain.loop ? frameCount - 1 : 0);
    const auto after = base + 1 < frameCount ? base + 1 : (grain.loop ? 0 : frameCount - 1);
    const auto after2 = after + 1 < frameCount ? after + 1
                                              : (grain.loop ? 0 : frameCount - 1);

    // Cubic Hermite interpolation with sample-rate/pitch-adjusted read steps.
    // This is smoother than linear interpolation but is not a band-limited
    // resampler; extreme upward transposition can still alias.
    const auto t = fraction;
    const auto t2 = t * t;
    const auto t3 = t2 * t;
    const auto w0 = 0.5 * (-t + 2.0 * t2 - t3);
    const auto w1 = 0.5 * (2.0 - 5.0 * t2 + 3.0 * t3);
    const auto w2 = 0.5 * (t + 4.0 * t2 - 3.0 * t3);
    const auto w3 = 0.5 * (-t2 + t3);
    const auto interpolate = [=](const float* data) noexcept
    {
        const auto value = static_cast<double>(data[before]) * w0
                         + static_cast<double>(data[base]) * w1
                         + static_cast<double>(data[after]) * w2
                         + static_cast<double>(data[after2]) * w3;
        const auto maximum = static_cast<double>(std::numeric_limits<float>::max());
        return std::isfinite(value)
            ? static_cast<float>(std::clamp(value, -maximum, maximum)) : 0.0f;
    };
    const auto leftValue = interpolate(left);
    return { leftValue, right == nullptr ? leftValue : interpolate(right) };
}

float Player::readWindow(std::uint32_t age, double scale) const noexcept
{
    const auto tablePosition = static_cast<double>(age) * scale;
    const auto first = std::min(static_cast<std::size_t>(tablePosition), windowTableSize - 1);
    const auto second = std::min(first + 1, windowTableSize - 1);
    const auto fraction = static_cast<float>(tablePosition - static_cast<double>(first));
    return hannWindow[first] + fraction * (hannWindow[second] - hannWindow[first]);
}

core::sample::StereoSample Player::process(const core::sample::SampleData& sample,
                                           const Parameters& input) noexcept
{
    if (!isReady())
        return {};

    if (sample.numFrames() == 0 || (sample.numChannels() != 1 && sample.numChannels() != 2)
        || !std::isfinite(sample.sampleRate()) || sample.sampleRate() <= 0.0)
        return {};

    setParameters(input);
    const auto& parameters = currentParameters;
    if (initialLaunchPending)
    {
        launchGrain(sample, initialLaunchParameters);
        initialLaunchPending = false;
    }

    const auto sourceStep = sample.sampleRate() / outputRate * pitchRatio;
    const auto* leftData = sample.channelData(0);
    const auto* rightData = sample.numChannels() == 1 || sample.hasIdenticalChannels()
                          ? nullptr : sample.channelData(1);
    const auto sampleFrames = sample.numFrames();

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

        const auto window = static_cast<double>(readWindow(grain.age, grain.windowScale));
        const auto value = readSample(leftData, rightData, sampleFrames, grain);
        left += static_cast<double>(value.left) * window;
        right += static_cast<double>(value.right) * window;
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
            launchGrain(sample, parameters);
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
